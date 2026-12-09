#ifndef ROTORSERVER_H
#define ROTORSERVER_H

#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>

#include <globals.h>


namespace RotorServer {

    // => Check an http request for authentication, any user role is accepted
    // (see Users.h for role checks)
    // @param request: Pointer to AsyncWebServerRequest
    // @return False if not authenticated, else true
    bool authenticateRequest(AsyncWebServerRequest *request);

    // Rotor Server Class
    // ------------------
    // - wraps AsyncWebServer
    class RotorServer {
    private:
        Preferences config_prefs;

        // => Add routes to server
        void addRoutes();

    public:
        // Server
        AsyncWebServer *server = nullptr;

        // Configuration
        struct {
            uint16_t port = sta_default_port;
        } config;

        // => Load server config from Preferences
        void loadConfig();
        // => Save server config in Preferences
        bool saveConfig();
        // => Reset server config
        bool resetConfig();
        // => Print current server config to Serial
        void printConfig() const;

        // Constructor
        RotorServer() {}
        // Deconstructor
        ~RotorServer() { delete server; }
        // => Init server
        void init();
    };
}

// Expose global server instance
extern RotorServer::RotorServer rotor_server;

#endif //ROTORSERVER_H
