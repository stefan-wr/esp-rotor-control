#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>

#include <globals.h>
#include <RotorController.h>  // Exposes Global: rotor_ctrl
#include <WiFiFunctions.h>
#include <RotorServer.h>
#include <RotorSocket.h>      // Exposes Global: websocket
#include <Firmware.h>         // Exposes Global: firmware
#include <Users.h>

#include <AppIndex.h>
#include <AppAssets.h>

#define CONFIG_PREFS_KEY "serverPrefs"

namespace RotorServer {

  // => Check an http request for authentication, any user role is accepted
  // @param request: Pointer to AsyncWebServerRequest
  // @return False if not authenticated, else true
  bool authenticateRequest(AsyncWebServerRequest *request) {
    return Users::require(request, Users::ROLE_VIEW);
  }


  // ==============================
  // Server Config
  // ==============================

  // => Load server config from Preferences
  void RotorServer::loadConfig() {
    if (!config_prefs.begin(CONFIG_PREFS_KEY, true) && verbose) {
      Serial.println("[Server] Could not load server configuration! Use default configuration instead.");
    }
    config.port = config_prefs.getUShort("port", sta_default_port);
    config_prefs.end();
  }

  // => Save server config in Preferences
  bool RotorServer::saveConfig() {
    if (!config_prefs.begin(CONFIG_PREFS_KEY, false)) {
      Serial.println("[Server] Error: Could not save server configuration!");
      return false;
    };
    config_prefs.putUShort("port", config.port);
    config_prefs.end();
    return true;
  }

  // => Reset server config in Preferences
  bool RotorServer::resetConfig() {
    config.port = sta_default_port;
    return saveConfig();
  }

  // => Print current server config to Serial
  void RotorServer::printConfig() const {
    Serial.print("[Server] config from PREFS: (Port) ");
    Serial.println(config.port);
  }


  // ==============================
  // Server
  // ==============================

  // => Init server
  void RotorServer::init() {
    loadConfig();
    Users::init();
    server = new AsyncWebServer(config.port);
    addRoutes();
    RotorSocket::initWebsocket();
    server->addHandler(&websocket);
    server->begin();
  }


  // ***********************
  // => Add routes to server
  // ***********************
  void RotorServer::addRoutes() {
    /*
    // Add headers for CORS preflight request when uploading firmware from VUE dev environment
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "http://localhost:5173");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type, Token");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Credentials", "true");
    DefaultHeaders::Instance().addHeader("Access-Control-Max-Age:", "10");
    DefaultHeaders::Instance().addHeader("Access-Control-Expose-Headers", "Token");
    */
    
  // Catch all route
    server->onNotFound([](AsyncWebServerRequest *request) {
      if (request->method() == HTTP_OPTIONS) {
          // CORS preflight
        request->send(200);
      } else if (request->url().equals("/ws")) {
        // WebSocket upgrade rejected by Users::socketFilter
        request->send(401, "text/plain", "unauthorized");
      } else {
        // Send root, necessary for page reloads in Vue-App (redirect won't work)
        if (!authenticateRequest(request)) { return; }
        AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html_gzip, index_html_gzip_len);
        response->addHeader("Content-Encoding", "gzip");
        response->addHeader("cache-control", "private, max-age=86400");
        request->send(response);
      }
    });


    // Root route, Vue-App index file
    server->on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
      if (!authenticateRequest(request)) { return; }
      AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html_gzip, index_html_gzip_len);
      response->addHeader("Content-Encoding", "gzip");
      response->addHeader("cache-control", "private, max-age=86400");
      request->send(response);
    });


    // Fonts
    // -----
    server->on("/inter-regular.woff2", HTTP_GET, [](AsyncWebServerRequest* request) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "font/woff2", inter_regular_woff2, inter_regular_woff2_len);
      response->addHeader("cache-control", ASSET_CACHE_CONTROL);
      request->send(response);
    });

    server->on("/inter-700.woff2", HTTP_GET, [](AsyncWebServerRequest* request) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "font/woff2", inter_700_woff2, inter_700_woff2_len);
      response->addHeader("cache-control", ASSET_CACHE_CONTROL);
      request->send(response);
    });

    // Favicons
    // --------
    server->on("/favicon-16x16.png", HTTP_GET, [](AsyncWebServerRequest* request) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "image/png", favicon_16x16_png, favicon_16x16_png_len);
      response->addHeader("cache-control", ASSET_CACHE_CONTROL);
      request->send(response);
    });

    server->on("/favicon-32x32.png", HTTP_GET, [](AsyncWebServerRequest* request) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "image/png", favicon_32x32_png, favicon_32x32_png_len);
      response->addHeader("cache-control", ASSET_CACHE_CONTROL);
      request->send(response);
    });

    server->on("/apple-touch-icon.png", HTTP_GET, [](AsyncWebServerRequest* request) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "image/png", apple_touch_icon_png, apple_touch_icon_png_len);
      response->addHeader("cache-control", ASSET_CACHE_CONTROL);
      request->send(response);
    });


    // Reboot ESP
    server->on("/reboot", HTTP_GET, [](AsyncWebServerRequest* request) {
      if (!Users::require(request, Users::ROLE_ADMIN)) { return; }
      request->send(200);
      delay(1000);
      ESP.restart();
    });


    // Authenticate: returns user, role and a token for the WebSocket
    server->on("/authenticate", HTTP_GET, Users::handleAuthenticate);


    // URLS not available in demo mode
    #ifndef DEMO_MODE
    // Disconnect ESP from network
    server->on("/disconnect", HTTP_GET, [](AsyncWebServerRequest* request) {
      if (!Users::require(request, Users::ROLE_ADMIN)) { return; }
      request->send(200);
      WiFiFunctions::resetCredentials();
      delay(1000);
      ESP.restart();
    });

    // Request a firmware udate
    server->on("/request-update", HTTP_POST, Firmware::handleUpdateRequest);

    // Update firmware
    server->on("/update", HTTP_POST, Firmware::handleFirmwareResponse, Firmware::handleFirmwareUpload);   
    #endif
  }
}

RotorServer::RotorServer rotor_server;
