#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>

#include <globals.h>
#include <RotorController.h>    // Exposes Global: rotor_ctrl
#include <Settings.h>
#include <Pins.h>
#include <Favorites.h>
#include <Screen.h>             // Exposes Global: screen
#include <RotorSocket.h>
#include <Mqtt.h>
#include <Rotctld.h>
#include <Users.h>

#define SOCKET_URL "/ws"


extern Favorites favorites;
extern String lock_msg;

AsyncWebSocket websocket(SOCKET_URL);

namespace RotorSocket {
  // Number of connected socket clients
  uint8_t clients_connected;

  // Forward-declare functions
  void socketReceive(AsyncWebSocketClient* client, char* msg, const size_t len);
  void onSocketEvent(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len);

  // => Add event handler to socket
  void initWebsocket() {
    websocket.onEvent(onSocketEvent);
    // Reject WebSocket upgrades without a valid login
    websocket.setFilter(Users::socketFilter);
  }

  // ********************
  // Socket event handler
  // ********************

  void onSocketEvent(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len) {
    switch (type) {
      case WS_EVT_CONNECT:
        ++clients_connected;

        // Assign user and role, close unauthenticated clients
        if (!Users::socketConnect(client)) { break; }
        Users::sendAuth(client);
        if (Users::socketRole(client->id()) == Users::ROLE_ADMIN) {
          Users::sendUsers();
        }

        // -----

        websocket.textAll(lock_msg);
        Settings::sendSettings();
        Mqtt::sendSettings();
        Rotctld::sendSettings();
        Pins::send();
        rotor_ctrl.messenger.sendSpeed();
        rotor_ctrl.messenger.sendCalibration();
        rotor_ctrl.messenger.sendLastRotation(false);
        favorites.send();

        // -----

        Serial.print("[Websocket] Client ");
        Serial.print(client->id());
        Serial.print(" connected with IP: ");
        Serial.println(client->remoteIP());
        break;

    case WS_EVT_DISCONNECT:
        --clients_connected;
        Users::socketDisconnect(client->id());
        Serial.print("[Websocket] Client ");
        Serial.print(client->id());
        Serial.println(" disconnected.");
        break;

      case WS_EVT_ERROR:
        Serial.println("[WebSocket] Error received.");
        break;

      case WS_EVT_PONG:
        Serial.println("[WebSocket] Got pinged.");
        break;     

      case WS_EVT_DATA:
        AwsFrameInfo * info = (AwsFrameInfo*) arg;
        if(info->final && info->index == 0 && info->len == len){
          // The whole message is a single frame and was fully received
          if(info->opcode == WS_TEXT) {
            data[len] = 0;

            // Print message
            if (verbose) {
              Serial.print("[Websocket] Data, client ");
              Serial.print(client->id());
              Serial.print(": ");
              Serial.println((char*) data);
            }

            // Receive
            socketReceive(client, (char*) data, len);

          } else {
            Serial.println("[Websocket] Binary data received unexpectedly.");
          }
        } else {
          Serial.println("[Websocket] Data recieved in multiple frames.");
        }
        break;
    }
  }    


  // ***********************
  // Socket receive function
  // ***********************

  // => Minimum role needed to send a message type
  Users::Role requiredRole(const String &identifier) {
    if (identifier == MSG_ID_ROTOR || identifier == MSG_ID_LOCK || identifier == MSG_ID_FAVORITES) {
      return Users::ROLE_ROTATE;
    }
    // Calibration, settings, pins, users and anything unknown
    return Users::ROLE_ADMIN;
  }

  void socketReceive(AsyncWebSocketClient* client, char* msg, const size_t len) {
    // Separate message from identifier, separated by '|'
    int sep_idx;  // Index of separator
    for(sep_idx = 0; sep_idx < len; ++sep_idx) {
      if (msg[sep_idx] == '|') { break; }
    }

    // Split message by inserting null-terminator
    if (sep_idx != 0 && sep_idx != len) {
      msg[sep_idx] = '\0';
    } else {
      Serial.println("[Websocket] Error: Could not parse message.");
      return;
    }

    String identifier(msg);

    // ----- ACCESS CONTROL -----
    // --------------------------
    if (Users::socketRole(client->id()) < requiredRole(identifier)) {
      Serial.print("[Websocket] Denied '");
      Serial.print(identifier);
      Serial.print("' from client ");
      Serial.println(client->id());
      // Undo optimistic UI changes on this client
      if (identifier == MSG_ID_FAVORITES) {
        favorites.send();
      } else if (identifier == MSG_ID_LOCK) {
        client->text(lock_msg);
      }
      Users::sendAuth(client);
      return;
    }

    // ----- USERS -----
    // -----------------
    if (identifier == MSG_ID_USERS) {
      Users::receive(client, msg + sep_idx + 1);
      return;
    }

    // ----- ROTOR -----
    // -----------------
    if (identifier == MSG_ID_ROTOR) {
      // Deserialize JSON
      StaticJsonDocument<50> doc;
      DeserializationError err = deserializeJson(doc, msg + sep_idx + 1);

      // Test wether deserialization succeeded
      if (err) {
        Serial.print("[Websocket] Error: JSON parse failed: ");
        Serial.println(err.f_str());
        return;
      }

      // \/\/ Unpack message \/\/
      // Rotation
      JsonVariant val;
      val = doc["rotation"];
      if (!val.isNull()) {
        switch (val.as<const int>()) {
          case 0: 
            rotor_ctrl.stop(); break;
          case -1:
            rotor_ctrl.startRotation(0); break;
          case 1:
            rotor_ctrl.startRotation(1); break;
        }
      }

      // Speed
      val = doc["speed"];
      if (!val.isNull()) {
        if (val < 0) {
          rotor_ctrl.setMaxSpeed(0);
        } else if (val > 100) {
          rotor_ctrl.setMaxSpeed(100);
        } else {
          rotor_ctrl.setMaxSpeed(val.as<const uint8_t>());
        }
      }

      // Auto-rotation request
      val = doc["target"];
      if (!val.isNull()) {
        JsonVariant use_overlap = doc["useOverlap"];
        JsonVariant use_smooth_speed = doc["useSmoothSpeed"];

        if (!use_overlap.isNull() && !use_smooth_speed.isNull()) {
          rotor_ctrl.rotateTo(val.as<const float>(),
                              use_overlap.as<const bool>(),
                              use_smooth_speed.as<const bool>());
        }
      }
    }

    // ----- CALIBRATION -----
    // -----------------------
    if (identifier == MSG_ID_CALIBRATION) {
      // Deserialize JSON
      StaticJsonDocument<100> doc;
      DeserializationError err = deserializeJson(doc, msg + sep_idx + 1);

      // Test wether deserialization succeeded
      if (err) {
        Serial.print("[Websocket] Error: JSON parse failed: ");
        Serial.println(err.f_str());
        return;
      }

      // \/\/ Unpack message \/\/
      // Calibration
      JsonVariant cal_u1 = doc["u1"];
      JsonVariant cal_u2 = doc["u2"];
      JsonVariant cal_a1 = doc["a1"];
      JsonVariant cal_a2 = doc["a2"];
      if (!cal_u1.isNull() && !cal_u2.isNull()
          && !cal_a1.isNull() && !cal_a2.isNull()) {
        rotor_ctrl.setCalibration(cal_u1.as<const float>(), cal_u2.as<const float>(),
                                  cal_a1.as<const float>(), cal_a2.as<const float>());
      }

      // Angle offset
      JsonVariant offset = doc["offset"];
      if (!offset.isNull()) {
        rotor_ctrl.setAngleOffset(offset.as<float>());
      }

      // Voltage divider
      JsonVariant div_r1 = doc["r1"];
      JsonVariant div_r2 = doc["r2"];
      if (!div_r1.isNull() && !div_r2.isNull()) {
        rotor_ctrl.setDivider(div_r1.as<float>(), div_r2.as<float>());
      }
    }

    // ----- SETTINGS -----
    // --------------------
    if (identifier == MSG_ID_SETTINGS) {
      // Deserialize JSON
      StaticJsonDocument<768> doc;
      DeserializationError err = deserializeJson(doc, msg + sep_idx + 1);

      // Test wether deserialization succeeded
      if (err) {
        Serial.print("[Websocket] Error: JSON parse failed: ");
        Serial.println(err.f_str());
        return;
      }

      // \/\/ Unpack message \/\/
      // Hostname & firmware URL, distribute current values even if invalid
      JsonVariant cfg_hostname = doc["hostname"];
      JsonVariant cfg_fw_url = doc["firmwareUrl"];
      if (!cfg_hostname.isNull() || !cfg_fw_url.isNull()) {
        if (!cfg_hostname.isNull()) {
          Settings::setHostname(cfg_hostname.as<String>());
        }
        if (!cfg_fw_url.isNull()) {
          Settings::setFirmwareUrl(cfg_fw_url.as<String>());
        }
        Settings::sendConfig();
      }

      // MQTT, all keys are sent together by the UI. Distribute current values even if invalid.
      JsonVariant mqtt_enabled = doc["mqttEnabled"];
      if (!mqtt_enabled.isNull()) {
        JsonVariant mqtt_password = doc["mqttPassword"];
        String password;
        if (!mqtt_password.isNull()) {
          password = mqtt_password.as<String>();
        }
        Mqtt::setConfig(mqtt_enabled.as<bool>(),
                        doc["mqttHost"] | Mqtt::config.host,
                        doc["mqttPort"] | Mqtt::config.port,
                        doc["mqttUser"] | Mqtt::config.user,
                        mqtt_password.isNull() ? nullptr : &password,
                        doc["mqttTopic"] | Mqtt::config.topic);
        Mqtt::sendSettings();
      }

      // Hamlib rotctld, all keys are sent together by the UI. Distribute current values even if invalid.
      JsonVariant rotctld_enabled = doc["rotctldEnabled"];
      if (!rotctld_enabled.isNull()) {
        Rotctld::setConfig(rotctld_enabled.as<bool>(),
                           doc["rotctldPort"] | Rotctld::config.port,
                           doc["rotctldControl"] | Rotctld::config.allow_control,
                           doc["rotctldParkAz"] | Rotctld::config.park_az);
        Rotctld::sendSettings();
      }

      // Screen
      JsonVariant val;
      val = doc["useScreen"];
      if (!val.isNull()) {
        if (!val.as<const bool>()) {
          use_screen = false;
          screen.disable();
        } else {
          use_screen = true;
          screen.enable();
        }
        // Distribute to clients
        Settings::sendScreen();
      }

      // Speed control via PWM
      val = doc["usePWM"];
      if (!val.isNull()) {
        rotor_ctrl.setUsePWM(val.as<const bool>());
        // Distribute to clients
        Settings::sendRotorSettings();
      }

      // PWM frequency
      val = doc["pwmFreq"];
      if (!val.isNull()) {
        rotor_ctrl.setPWMFreq(val.as<const uint32_t>());
        // Distribute to clients
        Settings::sendRotorSettings();
      }

      // Reverse delay in ms
      val = doc["reverseDelay"];
      if (!val.isNull()) {
        rotor_ctrl.setReverseDelay(val.as<const uint32_t>());
        // Distribute to clients
        Settings::sendRotorSettings();
      }
    }

    // ----- PINS -----
    // ----------------
    if (identifier == MSG_ID_PINS) {
      // Deserialize JSON
      StaticJsonDocument<192> doc;
      DeserializationError err = deserializeJson(doc, msg + sep_idx + 1);

      // Test wether deserialization succeeded
      if (err) {
        Serial.print("[Websocket] Error: JSON parse failed: ");
        Serial.println(err.f_str());
        return;
      }

      // Store and distribute to clients
      Pins::set(doc.as<JsonVariantConst>());
      Pins::send();
    }

    // ----- FAVORITES -----
    // ---------------------
    if(identifier == MSG_ID_FAVORITES) {
      // For favorites, just save the JSON message with
      // the identifier rejoined by inserting back '|' into msg
      msg[sep_idx] = '|';
      favorites.set(msg);
    }

    // ----- LOCK -----
    // ----------------
    if (identifier == MSG_ID_LOCK) {
      // For lock, just distribute message to all clients
      msg[sep_idx] = '|';
      lock_msg = (String) msg;
      websocket.textAll(msg);
    }
  }
}
