#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFi.h>
#include <math.h>
#include <string>

#include <globals.h>
#include <Rotctld.h>
#include <RotctlProtocol.h>
#include <RotorController.h>    // Exposes Global: rotor_ctrl
#include <RotorSocket.h>        // Exposes Global: websocket
#include <RotorServer.h>        // Exposes Global: rotor_server

#define ROTCTLD_PREFS_KEY "rotctldPrefs"
#define ROTCTLD_MAX_CLIENTS 4
#define ROTCTLD_MAX_LINE_LENGTH 128
#define ROTCTLD_DEFAULT_PORT 4533
#define ROTCTLD_MIN_AZ 0.0f
#define ROTCTLD_MAX_AZ 449.0f       // Same range as the web UI and MQTT
#define ROTCTLD_ROT_MODEL 2         // Hamlib NET rotctl

using namespace RotctlProtocol;

namespace Rotctld {
    Config config;

    Preferences rotctld_prefs;
    WiFiServer server(ROTCTLD_DEFAULT_PORT, ROTCTLD_MAX_CLIENTS);
    bool started = false;           // begin() was called (station mode)
    bool listening = false;
    bool restart_pending = false;   // Config changed -> restart server in loop()

    struct Client {
        WiFiClient socket;
        std::string buffer;         // Received data up to the next line end
        unsigned long last_ms = 0;  // Time of last received data
        bool active = false;
    };

    Client clients[ROTCTLD_MAX_CLIENTS];
    int manual_owner = -1;          // Client that started a manual rotation (move), -1: none
    uint8_t client_count_prev = 0;

    // ******
    // Config
    // ******

    // => Load config from PREFS
    void loadConfig() {
        if (rotctld_prefs.begin(ROTCTLD_PREFS_KEY, true)) {
            config.enabled = rotctld_prefs.getBool("enabled", false);
            config.port = rotctld_prefs.getUShort("port", ROTCTLD_DEFAULT_PORT);
            config.allow_control = rotctld_prefs.getBool("control", true);
            config.park_az = rotctld_prefs.getFloat("parkAz", 0.0f);
            rotctld_prefs.end();
        }
        if (config.port == 0) {
            config.port = ROTCTLD_DEFAULT_PORT;
        }
        if (isnan(config.park_az) || config.park_az < ROTCTLD_MIN_AZ || config.park_az > ROTCTLD_MAX_AZ) {
            config.park_az = 0.0f;
        }
        Serial.print("[rotctld] ");
        if (config.enabled) {
            Serial.print("Port: ");
            Serial.print(config.port);
            Serial.println(config.allow_control ? ", control allowed." : ", read only.");
        } else {
            Serial.println("disabled.");
        }
    }

    // => Save config to PREFS
    bool saveConfig() {
        if (!rotctld_prefs.begin(ROTCTLD_PREFS_KEY, false)) {
            Serial.println("[rotctld] Error: Could not open PREFS.");
            return false;
        }
        rotctld_prefs.putBool("enabled", config.enabled);
        rotctld_prefs.putUShort("port", config.port);
        rotctld_prefs.putBool("control", config.allow_control);
        rotctld_prefs.putFloat("parkAz", config.park_az);
        rotctld_prefs.end();
        return true;
    }

    // => Apply new config, save it and restart server
    bool setConfig(bool enabled, uint16_t port, bool allow_control, float park_az) {
        if (port == 0 || port == rotor_server.config.port) {
            Serial.println("[rotctld] Error: Invalid port (0 or the web server's port).");
            return false;
        }
        if (isnan(park_az) || park_az < ROTCTLD_MIN_AZ || park_az > ROTCTLD_MAX_AZ) {
            Serial.println("[rotctld] Error: Park azimuth out of range (0 to 449).");
            return false;
        }
        const bool needs_restart = enabled != config.enabled || port != config.port;
        config.enabled = enabled;
        config.port = port;
        config.allow_control = allow_control;
        config.park_az = park_az;
        if (needs_restart) {
            restart_pending = true;
        }
        return saveConfig();
    }

    // => Number of connected clients
    uint8_t clientCount() {
        uint8_t n = 0;
        for (const Client &c : clients) {
            if (c.active) {
                ++n;
            }
        }
        return n;
    }

    // => Send rotctld settings and client count to web clients
    void sendSettings() {
        String msg = MSG_ID_SETTINGS;
        msg += "|";

        StaticJsonDocument<192> doc;
        doc["rotctldEnabled"] = config.enabled;
        doc["rotctldPort"] = config.port;
        doc["rotctldControl"] = config.allow_control;
        doc["rotctldParkAz"] = config.park_az;
        doc["rotctldClients"] = clientCount();
        doc["rotctldListening"] = listening;

        serializeJson(doc, msg);
        websocket.textAll(msg);
    }

    // *******
    // Backend
    // *******

    // Executes the parsed commands on the rotor controller
    class RotorBackend : public Backend {
    public:
        int client_index = -1;      // Client whose commands are executed

        float getAzimuth() override {
            return rotor_ctrl.rotor.last_angle;
        }

        int setPosition(float az, float el) override {
            if (!config.allow_control) {
                return RIG_EACCESS;
            }
            // Accept -180..180 as sent by some clients
            if (az < 0.0f && az >= -180.0f) {
                az += 360.0f;
            }
            if (az < ROTCTLD_MIN_AZ || az > ROTCTLD_MAX_AZ + 0.5f) {
                return RIG_ELIMIT;
            }
            az = min(az, ROTCTLD_MAX_AZ);

            // Same target as the running auto rotation -> keep rotating, don't restart
            if (rotor_ctrl.is_auto_rotating &&
                (fabs(rotor_ctrl.auto_rotation_target - az) < 1.0f ||
                 fabs(rotor_ctrl.auto_rotation_target - (az + 360.0f)) < 1.0f)) {
                return RIG_OK;
            }
            manual_owner = -1;
            rotor_ctrl.rotateTo(az, true, true);
            return RIG_OK;
        }

        int stop() override {
            // Stopping is always allowed, also in read-only mode
            manual_owner = -1;
            rotor_ctrl.stop();
            return RIG_OK;
        }

        int park() override {
            if (!config.allow_control) {
                return RIG_EACCESS;
            }
            manual_owner = -1;
            rotor_ctrl.rotateTo(config.park_az, true, true);
            return RIG_OK;
        }

        int move(int direction, int speed) override {
            if (!config.allow_control) {
                return RIG_EACCESS;
            }
            uint8_t dir;
            switch (direction) {
                case ROT_MOVE_LEFT:
                case ROT_MOVE_UP_LEFT:
                case ROT_MOVE_DOWN_LEFT:
                    dir = 0;    // CCW
                    break;
                case ROT_MOVE_RIGHT:
                case ROT_MOVE_UP_RIGHT:
                case ROT_MOVE_DOWN_RIGHT:
                    dir = 1;    // CW
                    break;
                default:
                    return RIG_EINVAL;  // Elevation only, not available
            }
            if (speed != ROT_SPEED_NOCHANGE && speed != 0 && (speed < 1 || speed > 100)) {
                return RIG_EINVAL;
            }
            if (speed >= 1 && speed != rotor_ctrl.max_speed) {
                rotor_ctrl.setMaxSpeed((uint8_t) speed);
            }
            // Auto rotation or other direction running -> stop first
            if (rotor_ctrl.is_rotating && (rotor_ctrl.is_auto_rotating || rotor_ctrl.direction != dir)) {
                rotor_ctrl.stop();
            }
            rotor_ctrl.startRotation(dir);
            manual_owner = rotor_ctrl.is_rotating ? client_index : -1;
            return RIG_OK;
        }

        int reset(int) override {
            if (!config.allow_control) {
                return RIG_EACCESS;
            }
            return stop();
        }

        unsigned getStatus() override {
            if (!rotor_ctrl.is_rotating) {
                return 0;
            }
            return ROT_STATUS_MOVING | ROT_STATUS_MOVING_AZ |
                   (rotor_ctrl.direction ? ROT_STATUS_MOVING_RIGHT : ROT_STATUS_MOVING_LEFT);
        }

        std::string getInfo() override {
            std::string info = "RotorControl ESP32 v";
            info += version.c_str();
            return info;
        }

        float minAz() override { return ROTCTLD_MIN_AZ; }
        float maxAz() override { return ROTCTLD_MAX_AZ; }
        int model() override { return ROTCTLD_ROT_MODEL; }
    };

    RotorBackend backend;

    // ******
    // Server
    // ******

    // => Close a client, stop a manual rotation it started
    void closeClient(int i) {
        Client &c = clients[i];
        if (!c.active) {
            return;
        }
        c.socket.stop();
        c.buffer.clear();
        c.active = false;
        if (manual_owner == i) {
            manual_owner = -1;
            if (rotor_ctrl.is_rotating && !rotor_ctrl.is_auto_rotating) {
                Serial.println("[rotctld] Client disconnected during manual rotation, stopping rotor.");
                rotor_ctrl.stop();
            }
        }
        Serial.print("[rotctld] Client ");
        Serial.print(i);
        Serial.println(" disconnected.");
    }

    // => Start listening
    void startServer() {
        if (!config.enabled || !in_station_mode || listening) {
            return;
        }
        server.begin(config.port);
        server.setNoDelay(true);
        listening = true;
        Serial.print("[rotctld] Listening on port ");
        Serial.println(config.port);
    }

    // => Stop listening and close all clients
    void stopServer() {
        for (int i = 0; i < ROTCTLD_MAX_CLIENTS; ++i) {
            closeClient(i);
        }
        if (listening) {
            server.end();
            listening = false;
            Serial.println("[rotctld] Stopped.");
        }
    }

    // => Start the server if enabled, call once WiFi is connected
    void begin() {
        started = true;
        startServer();
    }

    // => Accept a new client. If all slots are in use, the client idle the longest is dropped.
    void acceptClients() {
        WiFiClient incoming = server.accept();
        if (!incoming) {
            return;
        }
        int slot = -1;
        for (int i = 0; i < ROTCTLD_MAX_CLIENTS; ++i) {
            if (!clients[i].active) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            slot = 0;
            for (int i = 1; i < ROTCTLD_MAX_CLIENTS; ++i) {
                if (millis() - clients[i].last_ms > millis() - clients[slot].last_ms) {
                    slot = i;
                }
            }
            Serial.println("[rotctld] Too many clients, dropping the one idle the longest.");
            closeClient(slot);
        }
        Client &c = clients[slot];
        c.socket = incoming;
        c.socket.setNoDelay(true);
        c.buffer.clear();
        c.last_ms = millis();
        c.active = true;
        Serial.print("[rotctld] Client ");
        Serial.print(slot);
        Serial.print(" connected from ");
        Serial.println(c.socket.remoteIP());
    }

    // => Read data of a client and execute complete lines
    void handleClient(int i) {
        Client &c = clients[i];
        if (!c.socket.connected()) {
            closeClient(i);
            return;
        }

        char buf[64];
        int avail;
        while ((avail = c.socket.available()) > 0) {
            int n = c.socket.read((uint8_t *) buf, min(avail, (int) sizeof(buf)));
            if (n <= 0) {
                break;
            }
            c.last_ms = millis();
            for (int k = 0; k < n; ++k) {
                const char ch = buf[k];
                if (ch != '\n' && ch != '\r') {
                    if (c.buffer.size() < ROTCTLD_MAX_LINE_LENGTH) {
                        c.buffer += ch;
                    }
                    continue;
                }
                if (c.buffer.empty()) {
                    continue;
                }
                if (verbose) {
                    Serial.print("[rotctld] Client ");
                    Serial.print(i);
                    Serial.print(": ");
                    Serial.println(c.buffer.c_str());
                }
                std::string response;
                backend.client_index = i;
                const bool keep_open = processLine(c.buffer, backend, response);
                c.buffer.clear();
                if (!response.empty()) {
                    c.socket.write((const uint8_t *) response.data(), response.size());
                }
                if (!keep_open) {
                    closeClient(i);
                    return;
                }
            }
        }
    }

    // => Accept clients and handle their commands, call from main loop
    void loop() {
        if (!started) {
            return;
        }

        // Config changed via web UI
        if (restart_pending) {
            restart_pending = false;
            stopServer();
            startServer();
            sendSettings();
        }

        if (!listening) {
            return;
        }

        acceptClients();
        for (int i = 0; i < ROTCTLD_MAX_CLIENTS; ++i) {
            if (clients[i].active) {
                handleClient(i);
            }
        }

        // Manual rotation was stopped by someone else
        if (manual_owner >= 0 && !rotor_ctrl.is_rotating) {
            manual_owner = -1;
        }

        // Client count changed -> tell web clients
        const uint8_t count = clientCount();
        if (count != client_count_prev) {
            client_count_prev = count;
            sendSettings();
        }
    }
}
