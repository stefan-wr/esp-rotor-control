#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <Wire.h>

#include <globals.h>
#include <Pins.h>
#include <RotorSocket.h>        // Exposes Global: websocket

// Pins in use
uint8_t wifi_led_pin = default_wifi_led_pin;
uint8_t multi_button_pin = default_multi_button_pin;
uint8_t rot_pins[2] = {default_rot_pins[0], default_rot_pins[1]};
uint8_t speed_pin = default_speed_pin;
uint8_t sda_pin = default_sda_pin;
uint8_t scl_pin = default_scl_pin;

namespace Pins {

    // Pin functions
    enum { LED, BUTTON, CCW, CW, SPEED, SDA_, SCL_, N_PINS };

    // JSON keys
    const char* const keys[N_PINS] = {"led", "button", "ccw", "cw", "speed", "sda", "scl"};

    const uint8_t defaults[N_PINS] = {
        default_wifi_led_pin, default_multi_button_pin,
        default_rot_pins[0], default_rot_pins[1],
        default_speed_pin, default_sda_pin, default_scl_pin
    };

    uint8_t active[N_PINS];     // Pins in use
    uint8_t stored[N_PINS];     // Pins that will be used after next reboot

    // => Test wether a pin can be used for a function.
    // Keep in sync with lists in UI (settings store).
    bool isAllowed(const uint8_t function, const uint8_t pin) {
        switch (pin) {
            // Only DAC pins can be used for speed
            case 25: case 26:
                return true;

            // Pulled low or toggling during boot -> active-low rotation outputs could start the rotor
            case 4: case 13: case 14:
                return function != SPEED && function != CCW && function != CW;

            case 16: case 17: case 18: case 19: case 21: case 22: case 23: case 27: case 32: case 33:
                return function != SPEED;

            // Not allowed: boot strapping (0, 2, 5, 12, 15), serial (1, 3),
            // flash (6 - 11), input-only (34 - 39) or non-existent pins
            default:
                return false;
        }
    }

    // => Test wether all pins are allowed and no pin is used twice
    bool isValid(const uint8_t* pins) {
        for (uint8_t i = 0; i < N_PINS; ++i) {
            if (!isAllowed(i, pins[i])) { return false; }
            for (uint8_t j = 0; j < i; ++j) {
                if (pins[i] == pins[j]) { return false; }
            }
        }
        return true;
    }

    // => Load stored pins and apply them
    void init() {
        memcpy(stored, defaults, N_PINS);

        Preferences prefs;
        uint8_t loaded[N_PINS];
        prefs.begin("pinPrefs", true);
        if (prefs.getBytesLength("pins") == N_PINS
            && prefs.getBytes("pins", loaded, N_PINS) == N_PINS) {
            if (isValid(loaded)) {
                memcpy(stored, loaded, N_PINS);
            } else {
                Serial.println("[Pins] Stored pins are not valid, using defaults.");
            }
        }
        prefs.end();

        memcpy(active, stored, N_PINS);
        wifi_led_pin = active[LED];
        multi_button_pin = active[BUTTON];
        rot_pins[0] = active[CCW];
        rot_pins[1] = active[CW];
        speed_pin = active[SPEED];
        sda_pin = active[SDA_];
        scl_pin = active[SCL_];

        // Used by all following calls to Wire.begin()
        Wire.setPins(sda_pin, scl_pin);

        Serial.print("[Pins]");
        for (uint8_t i = 0; i < N_PINS; ++i) {
            Serial.printf(" %s: %u", keys[i], active[i]);
        }
        Serial.println();
    }

    // => Validate and store pins from message
    void set(JsonVariantConst msg) {
        uint8_t pins[N_PINS];

        if (msg["reset"] == true) {
            memcpy(pins, defaults, N_PINS);
        } else {
            // All pins are required
            for (uint8_t i = 0; i < N_PINS; ++i) {
                if (!msg[keys[i]].is<uint8_t>()) {
                    Serial.println("[Pins] Rejected, message is incomplete.");
                    return;
                }
                pins[i] = msg[keys[i]].as<uint8_t>();
            }
            if (!isValid(pins)) {
                Serial.println("[Pins] Rejected, pins are not valid.");
                return;
            }
        }

        Preferences prefs;
        prefs.begin("pinPrefs", false);
        bool success = prefs.putBytes("pins", pins, N_PINS) == N_PINS;
        prefs.end();

        if (success) {
            memcpy(stored, pins, N_PINS);
            Serial.println("[Pins] Stored new pins, reboot to apply.");
        } else {
            Serial.println("[Pins] Failed to store pins.");
        }
    }

    // => Send stored pins to clients
    void send() {
        StaticJsonDocument<JSON_OBJECT_SIZE(N_PINS + 1)> doc;
        for (uint8_t i = 0; i < N_PINS; ++i) {
            doc[keys[i]] = stored[i];
        }
        doc["rebootRequired"] = memcmp(active, stored, N_PINS) != 0;

        String msg;
        serializeJson(doc, msg);
        websocket.textAll(String(MSG_ID_PINS) + "|" + msg);
    }
}
