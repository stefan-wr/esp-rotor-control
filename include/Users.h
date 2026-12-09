#ifndef USERS_H
#define USERS_H

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

#define MSG_ID_AUTH "AUTH"
#define MSG_ID_USERS "USERS"

// User accounts for the web frontend
// ----------------------------------
// - Each user has one role: view only, rotate or admin.
// - Passwords are stored as salted PBKDF2-HMAC-SHA256 hashes.
// - HTTP requests are authenticated with HTTP Basic auth.
// - WebSocket connections are authenticated with a short-lived, single-use
//   token from the "authenticate" route, passed as "?token=" in the socket URL.
namespace Users {

    enum Role : uint8_t {
        ROLE_NONE = 0,
        ROLE_VIEW = 1,      // Sees the rotor state, can't control the rotor
        ROLE_ROTATE = 2,    // Controls the rotor, can't change settings
        ROLE_ADMIN = 3      // Everything, incl. settings, users and firmware
    };

    const uint8_t MAX_USERS = 8;
    const uint8_t MAX_NAME_LENGTH = 32;
    const uint8_t MIN_PASSWORD_LENGTH = 4;
    const uint8_t MAX_PASSWORD_LENGTH = 64;

    // => Role name ("view", "rotate", "admin"), "" for ROLE_NONE
    const char* roleName(Role role);
    // => Parse role name, ROLE_NONE if unknown
    Role parseRole(const String &name);

    // => Load users from PREFS. Creates an admin from the old single
    // login (or the defaults) if no users are stored yet.
    void init();

    // => Name of the first admin, used by the AP config page
    String firstAdmin();

    // => Create or update a user. Empty password keeps the current one
    // (required for new users). ROLE_NONE keeps the current role.
    // @return "" on success, else an error key
    String setUser(const String &name, const String &password, Role role);

    // => Delete a user
    // @return "" on success, else an error key
    String deleteUser(const String &name);

    // => Replace all users with the default admin (AP mode reset)
    bool resetToDefault();

    // HTTP
    // ----

    // => Check HTTP Basic auth of a request
    // @return role of the authenticated user, ROLE_NONE if not authenticated
    Role authenticate(AsyncWebServerRequest *request, String *user = nullptr);

    // => Require a minimum role. Sends 401 (asks for login) or 403 and
    // returns false if not satisfied.
    bool require(AsyncWebServerRequest *request, Role min_role);

    // => Handler for the "authenticate" route: returns user, role and a
    // WebSocket token as JSON
    void handleAuthenticate(AsyncWebServerRequest *request);

    // WebSocket
    // ---------

    // => Filter for the WebSocket handler, rejects unauthenticated upgrades
    bool socketFilter(AsyncWebServerRequest *request);

    // => Call on WS_EVT_CONNECT. Closes the client if it was not authenticated.
    // @return false if the client was rejected
    bool socketConnect(AsyncWebSocketClient *client);

    // => Call on WS_EVT_DISCONNECT
    void socketDisconnect(uint32_t client_id);

    // => Role of a connected WebSocket client
    Role socketRole(uint32_t client_id);

    // => Send user name and role to a client
    void sendAuth(AsyncWebSocketClient *client);

    // => Send the user list to all admin clients
    void sendUsers();

    // => Handle a USERS message from an admin client
    void receive(AsyncWebSocketClient *client, const char *json);
}

#endif //USERS_H
