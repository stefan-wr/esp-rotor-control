#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <ESPAsyncWebServer.h>
#include <vector>

#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/base64.h>

#include <globals.h>
#include <Users.h>
#include <RotorSocket.h>    // Exposes Global: websocket

#define USERS_PREFS_KEY "users"
#define LEGACY_SERVER_PREFS_KEY "serverPrefs"
#define AUTH_REALM "RotorControl"
#define SOCKET_URL "/ws"

#define SALT_LENGTH 16
#define HASH_LENGTH 32
#define PBKDF2_ITERATIONS 1000

#define MAX_TOKENS 8
#define TOKEN_LENGTH 32
#define TOKEN_TTL_MS 30000UL
#define PENDING_TTL_MS 10000UL

namespace Users {

    // Stored user record, saved as one blob in PREFS
    struct User {
        char name[MAX_NAME_LENGTH + 1];
        uint8_t role;
        uint8_t salt[SALT_LENGTH];
        uint8_t hash[HASH_LENGTH];
    };

    // Single-use token for the WebSocket handshake
    struct Token {
        char token[TOKEN_LENGTH + 1];
        char user[MAX_NAME_LENGTH + 1];
        uint32_t created;
    };

    // Authenticated WebSocket handshake, waiting for WS_EVT_CONNECT
    struct Pending {
        AsyncClient *tcp;
        String user;
        Role role;
        uint32_t created;
    };

    // Authenticated WebSocket client
    struct SocketAuth {
        uint32_t id;
        String user;
        Role role;
    };

    User users[MAX_USERS];
    uint8_t n_users = 0;
    Token tokens[MAX_TOKENS];
    std::vector<Pending> pending;
    std::vector<SocketAuth> sockets;
    Preferences prefs;


    // ==============================
    // Helpers
    // ==============================

    const char* roleName(Role role) {
        switch (role) {
            case ROLE_VIEW: return "view";
            case ROLE_ROTATE: return "rotate";
            case ROLE_ADMIN: return "admin";
            default: return "";
        }
    }

    Role parseRole(const String &name) {
        if (name == "view") { return ROLE_VIEW; }
        if (name == "rotate") { return ROLE_ROTATE; }
        if (name == "admin") { return ROLE_ADMIN; }
        return ROLE_NONE;
    }

    // => User names: 1-32 chars of a-z, A-Z, 0-9, '.', '_', '-'
    bool isValidName(const String &name) {
        if (name.length() == 0 || name.length() > MAX_NAME_LENGTH) {
            return false;
        }
        for (size_t i = 0; i < name.length(); ++i) {
            const char c = name[i];
            if (!isalnum(c) && c != '.' && c != '_' && c != '-') {
                return false;
            }
        }
        return true;
    }

    bool isValidPassword(const String &password) {
        return password.length() >= MIN_PASSWORD_LENGTH && password.length() <= MAX_PASSWORD_LENGTH;
    }

    int findUser(const String &name) {
        for (uint8_t i = 0; i < n_users; ++i) {
            if (name.equals(users[i].name)) {
                return i;
            }
        }
        return -1;
    }

    uint8_t countAdmins() {
        uint8_t n = 0;
        for (uint8_t i = 0; i < n_users; ++i) {
            if (users[i].role == ROLE_ADMIN) { ++n; }
        }
        return n;
    }

    bool hashPassword(const String &password, const uint8_t *salt, uint8_t *out) {
        mbedtls_md_context_t ctx;
        mbedtls_md_init(&ctx);
        bool ok = mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1) == 0
                  && mbedtls_pkcs5_pbkdf2_hmac(&ctx, (const unsigned char*) password.c_str(), password.length(),
                                               salt, SALT_LENGTH, PBKDF2_ITERATIONS, HASH_LENGTH, out) == 0;
        mbedtls_md_free(&ctx);
        return ok;
    }

    // => Constant time compare
    bool equalBytes(const uint8_t *a, const uint8_t *b, size_t len) {
        uint8_t diff = 0;
        for (size_t i = 0; i < len; ++i) {
            diff |= a[i] ^ b[i];
        }
        return diff == 0;
    }

    bool setPassword(User &user, const String &password) {
        esp_fill_random(user.salt, SALT_LENGTH);
        return hashPassword(password, user.salt, user.hash);
    }

    bool checkPassword(const User &user, const String &password) {
        uint8_t hash[HASH_LENGTH];
        if (!hashPassword(password, user.salt, hash)) {
            return false;
        }
        return equalBytes(hash, user.hash, HASH_LENGTH);
    }

    bool save() {
        if (!prefs.begin(USERS_PREFS_KEY, false)) {
            Serial.println("[Users] Error: Could not save users!");
            return false;
        }
        bool ok = prefs.putBytes("list", users, sizeof(User) * n_users) == sizeof(User) * n_users;
        prefs.putUChar("count", n_users);
        prefs.end();
        return ok;
    }

    // => Close all WebSocket connections of a user, so they log in again
    // with their current password and role
    void closeSockets(const String &name) {
        std::vector<uint32_t> ids;
        for (const auto &s : sockets) {
            if (s.user == name) {
                ids.push_back(s.id);
            }
        }
        for (const uint32_t id : ids) {
            websocket.close(id, 1008, "Account changed");
        }
    }

    // => Invalidate open tokens of a user
    void dropTokens(const String &name) {
        for (auto &t : tokens) {
            if (name.equals(t.user)) {
                t.token[0] = '\0';
                t.user[0] = '\0';
            }
        }
    }

    // => Create the first admin
    bool createAdmin(const String &name, const String &password) {
        n_users = 0;
        User &u = users[0];
        memset(&u, 0, sizeof(User));
        strlcpy(u.name, isValidName(name) ? name.c_str() : sta_default_user.c_str(), sizeof(u.name));
        u.role = ROLE_ADMIN;
        if (!setPassword(u, password.length() ? password : sta_default_pw)) {
            return false;
        }
        n_users = 1;
        return save();
    }


    // ==============================
    // Users
    // ==============================

    void init() {
        n_users = 0;
        if (prefs.begin(USERS_PREFS_KEY, true)) {
            uint8_t count = prefs.getUChar("count", 0);
            if (count > 0 && count <= MAX_USERS
                && prefs.getBytesLength("list") == sizeof(User) * count
                && prefs.getBytes("list", users, sizeof(User) * count) == sizeof(User) * count) {
                n_users = count;
            }
            prefs.end();
        }

        if (n_users && countAdmins()) {
            Serial.print("[Users] Loaded ");
            Serial.print(n_users);
            Serial.println(" user(s).");
            return;
        }

        // No users yet (first boot after the update): take over the old single
        // login as admin, so existing installs keep working with their login.
        String name = sta_default_user;
        String password = sta_default_pw;
        Preferences legacy;
        if (legacy.begin(LEGACY_SERVER_PREFS_KEY, false)) {
            name = legacy.getString("user", sta_default_user);
            password = legacy.getString("password", sta_default_pw);
            createAdmin(name, password);
            // Don't keep the plaintext password
            legacy.remove("password");
            legacy.end();
        } else {
            createAdmin(name, password);
        }
        Serial.print("[Users] Created admin user: ");
        Serial.println(users[0].name);
    }

    String firstAdmin() {
        for (uint8_t i = 0; i < n_users; ++i) {
            if (users[i].role == ROLE_ADMIN) {
                return users[i].name;
            }
        }
        return sta_default_user;
    }

    String setUser(const String &name, const String &password, Role role) {
        if (!isValidName(name)) {
            return "invalidName";
        }
        if (password.length() && !isValidPassword(password)) {
            return "invalidPassword";
        }

        int idx = findUser(name);
        if (idx < 0) {
            // New user
            if (n_users >= MAX_USERS) {
                return "maxUsers";
            }
            if (!password.length()) {
                return "invalidPassword";
            }
            if (role == ROLE_NONE) {
                return "invalidRole";
            }
            User &u = users[n_users];
            memset(&u, 0, sizeof(User));
            strlcpy(u.name, name.c_str(), sizeof(u.name));
            u.role = role;
            if (!setPassword(u, password)) {
                return "saveFailed";
            }
            ++n_users;
        } else {
            // Existing user
            User &u = users[idx];
            if (role != ROLE_NONE && role != ROLE_ADMIN && u.role == ROLE_ADMIN && countAdmins() <= 1) {
                return "lastAdmin";
            }
            if (password.length() && !setPassword(u, password)) {
                return "saveFailed";
            }
            if (role != ROLE_NONE) {
                u.role = role;
            }
            dropTokens(name);
            closeSockets(name);
        }

        if (!save()) {
            return "saveFailed";
        }
        Serial.print("[Users] Saved user: ");
        Serial.println(name);
        return "";
    }

    String deleteUser(const String &name) {
        int idx = findUser(name);
        if (idx < 0) {
            return "unknownUser";
        }
        if (users[idx].role == ROLE_ADMIN && countAdmins() <= 1) {
            return "lastAdmin";
        }
        for (uint8_t i = idx; i + 1 < n_users; ++i) {
            users[i] = users[i + 1];
        }
        --n_users;
        dropTokens(name);
        closeSockets(name);
        if (!save()) {
            return "saveFailed";
        }
        Serial.print("[Users] Deleted user: ");
        Serial.println(name);
        return "";
    }

    bool resetToDefault() {
        for (auto &t : tokens) {
            t.token[0] = '\0';
        }
        return createAdmin(sta_default_user, sta_default_pw);
    }


    // ==============================
    // HTTP
    // ==============================

    Role authenticate(AsyncWebServerRequest *request, String *user) {
        if (!request->hasHeader("Authorization")) {
            return ROLE_NONE;
        }
        String value = request->getHeader("Authorization")->value();
        if (value.length() < 7 || !value.substring(0, 6).equalsIgnoreCase("Basic ")) {
            return ROLE_NONE;
        }
        value = value.substring(6);
        value.trim();

        // Decode "name:password"
        unsigned char decoded[MAX_NAME_LENGTH + MAX_PASSWORD_LENGTH + 2];
        size_t len = 0;
        if (mbedtls_base64_decode(decoded, sizeof(decoded) - 1, &len,
                                  (const unsigned char*) value.c_str(), value.length()) != 0) {
            return ROLE_NONE;
        }
        decoded[len] = '\0';
        char *sep = strchr((char*) decoded, ':');
        if (!sep) {
            return ROLE_NONE;
        }
        *sep = '\0';
        String name((char*) decoded);
        String password(sep + 1);
        memset(decoded, 0, sizeof(decoded));

        int idx = findUser(name);
        if (idx < 0 || !checkPassword(users[idx], password)) {
            return ROLE_NONE;
        }
        if (user) {
            *user = name;
        }
        return (Role) users[idx].role;
    }

    bool require(AsyncWebServerRequest *request, Role min_role) {
        Role role = authenticate(request);
        if (role == ROLE_NONE) {
            request->requestAuthentication(AUTH_REALM, false);
            return false;
        }
        if (role < min_role) {
            request->send(403, "text/plain", "forbidden");
            return false;
        }
        return true;
    }

    void handleAuthenticate(AsyncWebServerRequest *request) {
        String name;
        Role role = authenticate(request, &name);
        if (role == ROLE_NONE) {
            return request->requestAuthentication(AUTH_REALM, false);
        }

        // Use a free or the oldest token slot
        Token *slot = &tokens[0];
        for (auto &t : tokens) {
            if (!t.token[0]) {
                slot = &t;
                break;
            }
            if ((int32_t) (t.created - slot->created) < 0) {
                slot = &t;
            }
        }
        const char *chars = "0123456789abcdefghijklmnopqrstuvwxyz";
        for (uint8_t i = 0; i < TOKEN_LENGTH; ++i) {
            slot->token[i] = chars[esp_random() % 36];
        }
        slot->token[TOKEN_LENGTH] = '\0';
        strlcpy(slot->user, name.c_str(), sizeof(slot->user));
        slot->created = millis();

        StaticJsonDocument<192> doc;
        doc["user"] = name;
        doc["role"] = roleName(role);
        doc["token"] = (const char*) slot->token;
        String json;
        serializeJson(doc, json);
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", json);
        response->addHeader("Cache-Control", "no-store");
        request->send(response);
    }


    // ==============================
    // WebSocket
    // ==============================

    // => Use a token, returns the user's current role
    Role useToken(const String &token, String &name) {
        if (token.length() != TOKEN_LENGTH) {
            return ROLE_NONE;
        }
        for (auto &t : tokens) {
            if (t.token[0] && token.equals(t.token)) {
                bool fresh = millis() - t.created < TOKEN_TTL_MS;
                name = t.user;
                t.token[0] = '\0';  // single use
                t.user[0] = '\0';
                int idx = findUser(name);
                if (!fresh || idx < 0) {
                    return ROLE_NONE;
                }
                return (Role) users[idx].role;
            }
        }
        return ROLE_NONE;
    }

    bool socketFilter(AsyncWebServerRequest *request) {
        // Only check WebSocket upgrades, other handlers decide for other URLs
        if (!request->url().equals(SOCKET_URL)) {
            return true;
        }

        // Forget stale and reused entries
        const uint32_t now = millis();
        for (auto it = pending.begin(); it != pending.end();) {
            if (it->tcp == request->client() || now - it->created > PENDING_TTL_MS) {
                it = pending.erase(it);
            } else {
                ++it;
            }
        }

        // Token from "authenticate", or HTTP Basic auth if the browser sends it
        String name;
        Role role = ROLE_NONE;
        if (request->hasParam("token")) {
            role = useToken(request->getParam("token")->value(), name);
        }
        if (role == ROLE_NONE) {
            role = authenticate(request, &name);
        }
        if (role == ROLE_NONE) {
            Serial.println("[Websocket] Rejected unauthenticated connection.");
            return false;
        }

        pending.push_back({request->client(), name, role, now});
        return true;
    }

    bool socketConnect(AsyncWebSocketClient *client) {
        for (auto it = pending.begin(); it != pending.end(); ++it) {
            if (it->tcp == client->client()) {
                sockets.push_back({client->id(), it->user, it->role});
                Serial.print("[Websocket] Client ");
                Serial.print(client->id());
                Serial.print(" is user ");
                Serial.print(it->user);
                Serial.print(" (");
                Serial.print(roleName(it->role));
                Serial.println(")");
                pending.erase(it);
                return true;
            }
        }
        Serial.println("[Websocket] Closing client without authentication.");
        client->close(1008, "Unauthorized");
        return false;
    }

    void socketDisconnect(uint32_t client_id) {
        for (auto it = sockets.begin(); it != sockets.end(); ++it) {
            if (it->id == client_id) {
                sockets.erase(it);
                return;
            }
        }
    }

    Role socketRole(uint32_t client_id) {
        for (const auto &s : sockets) {
            if (s.id == client_id) {
                return s.role;
            }
        }
        return ROLE_NONE;
    }

    void sendAuth(AsyncWebSocketClient *client) {
        for (const auto &s : sockets) {
            if (s.id == client->id()) {
                StaticJsonDocument<128> doc;
                doc["user"] = s.user;
                doc["role"] = roleName(s.role);
                String msg = MSG_ID_AUTH "|";
                serializeJson(doc, msg);
                client->text(msg);
                return;
            }
        }
    }

    // => USERS message with the user list, and an error key if given
    String usersMsg(const String &error = "") {
        StaticJsonDocument<1024> doc;
        JsonArray list = doc.createNestedArray("users");
        for (uint8_t i = 0; i < n_users; ++i) {
            JsonObject u = list.createNestedObject();
            u["name"] = (const char*) users[i].name;
            u["role"] = roleName((Role) users[i].role);
        }
        if (error.length()) {
            doc["error"] = error;
        }
        String msg = MSG_ID_USERS "|";
        serializeJson(doc, msg);
        return msg;
    }

    void sendUsers() {
        String msg = usersMsg();
        for (const auto &s : sockets) {
            if (s.role == ROLE_ADMIN) {
                websocket.text(s.id, msg);
            }
        }
    }

    void receive(AsyncWebSocketClient *client, const char *json) {
        StaticJsonDocument<256> doc;
        DeserializationError err = deserializeJson(doc, json);
        if (err) {
            Serial.print("[Websocket] Error: JSON parse failed: ");
            Serial.println(err.f_str());
            return;
        }

        const String action = doc["action"] | "";
        const String name = doc["name"] | "";
        String result;
        if (action == "set") {
            String password = doc["password"] | "";
            const String role_name = doc["role"] | "";
            Role role = parseRole(role_name);
            if (role_name.length() && role == ROLE_NONE) {
                result = "invalidRole";
            } else {
                result = setUser(name, password, role);
            }
            password = String();
        } else if (action == "delete") {
            result = deleteUser(name);
        } else if (action != "get") {
            result = "invalidAction";
        }

        if (result.length()) {
            client->text(usersMsg(result));
        } else {
            sendUsers();
        }
    }
}
