#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#include <Settings.h>
#include <globals.h>
#include <WiFiFunctions.h>
#include <RotorController.h>    // Exposes Global: rotor_ctrl
#include <RotorSocket.h>

#define SETTINGS_BUFFER_SIZE 512
#define MAX_FIRMWARE_URL_LENGTH 200
#define MAX_HOSTNAME_LENGTH 31        // Arduino core hostname buffer is 32 bytes

namespace Settings {
    String settings_buffer;

    String hostname = default_hostname;
    String firmware_url = default_firmware_url;

    Preferences sys_prefs;

    // => Reserve message buffer
    void initBuffer() {
        settings_buffer.reserve(SETTINGS_BUFFER_SIZE);
    }

    // => Load device configuration from PREFS
    void loadConfig() {
        if (sys_prefs.begin("sysPrefs", true)) {
            hostname = sys_prefs.getString("hostname", default_hostname);
            firmware_url = sys_prefs.getString("fwUrl", default_firmware_url);
            sys_prefs.end();
        }
        if (!isValidHostname(hostname)) {
            hostname = default_hostname;
        }
        if (firmware_url.isEmpty()) {
            firmware_url = default_firmware_url;
        }
        Serial.print("[Settings] Hostname: ");
        Serial.println(hostname);
    }

    // => Check hostname for RFC 1123 label rules
    bool isValidHostname(const String &name) {
        const size_t len = name.length();
        if (len == 0 || len > MAX_HOSTNAME_LENGTH) {
            return false;
        }
        if (name[0] == '-' || name[len - 1] == '-') {
            return false;
        }
        for (size_t i = 0; i < len; ++i) {
            const char c = name[i];
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
                return false;
            }
        }
        return true;
    }

    // => Save a string to PREFS
    bool saveString(const char *key, const String &value) {
        if (!sys_prefs.begin("sysPrefs", false)) {
            Serial.println("[Settings] Error: Could not open PREFS.");
            return false;
        }
        sys_prefs.putString(key, value);
        sys_prefs.end();
        return true;
    }

    // => Set and save hostname, takes effect after reboot
    bool setHostname(String name) {
        name.trim();
        name.toLowerCase();
        if (!isValidHostname(name)) {
            Serial.println("[Settings] Error: Invalid hostname.");
            return false;
        }
        hostname = name;
        return saveString("hostname", hostname);
    }

    // => Set and save firmware list URL, empty string restores default
    bool setFirmwareUrl(String url) {
        url.trim();
        if (url.isEmpty()) {
            url = default_firmware_url;
        }
        if (url.length() > MAX_FIRMWARE_URL_LENGTH ||
            !(url.startsWith("http://") || url.startsWith("https://"))) {
            Serial.println("[Settings] Error: Invalid firmware URL.");
            return false;
        }
        firmware_url = url;
        return saveString("fwUrl", firmware_url);
    }

    // => Send general settings to clients
    void sendSettings() {
        settings_buffer = MSG_ID_SETTINGS;
        settings_buffer += "|"; 

        StaticJsonDocument<768> doc;
        doc["version"] = version;
        doc["espID"] = esp_id;
        doc["ssid"] = WiFiFunctions::wifi_config.ssid;
        doc["rssi"] = (String)WiFi.RSSI();
        doc["hasScreen"] = has_screen;
        doc["useScreen"] = use_screen;
        doc["adcOk"] = rotor_ctrl.rotor.getADCStatus();
        doc["usePWM"] = rotor_ctrl.rotor.getUsePWM();
        doc["pwmFreq"] = rotor_ctrl.rotor.getPWMFreq();
        doc["reverseDelay"] = rotor_ctrl.rotor.getReverseDelay();
        doc["md5"] = ESP.getSketchMD5();
        doc["bootMinutes"] = floor(millis() / 60000);
        doc["hostname"] = hostname;
        doc["firmwareUrl"] = firmware_url;

        serializeJson(doc, settings_buffer);
        websocket.textAll(settings_buffer);
    }

    // => Send device configuration to clients
    void sendConfig() {
        settings_buffer = MSG_ID_SETTINGS;
        settings_buffer += "|";

        StaticJsonDocument<384> doc;
        doc["hostname"] = hostname;
        doc["firmwareUrl"] = firmware_url;

        serializeJson(doc, settings_buffer);
        websocket.textAll(settings_buffer);
    }

    // => Send screen setting to clients
    void sendScreen() {
        settings_buffer = MSG_ID_SETTINGS;
        settings_buffer += "|"; 

        StaticJsonDocument<16> doc;
        doc["useScreen"] = use_screen;

        serializeJson(doc, settings_buffer);
        websocket.textAll(settings_buffer); 
    }

    // => Send rotor settings to clients
    void sendRotorSettings() {
        settings_buffer = MSG_ID_SETTINGS;
        settings_buffer += "|";

        StaticJsonDocument<64> doc;
        doc["usePWM"] = rotor_ctrl.rotor.getUsePWM();
        doc["pwmFreq"] = rotor_ctrl.rotor.getPWMFreq();
        doc["reverseDelay"] = rotor_ctrl.rotor.getReverseDelay();

        serializeJson(doc, settings_buffer);
        websocket.textAll(settings_buffer);
    }

    // => Send on-time to clients
    void sendBootTime() {
        settings_buffer = MSG_ID_SETTINGS;
        settings_buffer += "|"; 

        StaticJsonDocument<48> doc;
        doc["bootMinutes"] = floor(millis() / 60000);

        serializeJson(doc, settings_buffer);
        websocket.textAll(settings_buffer); 
    }
}
