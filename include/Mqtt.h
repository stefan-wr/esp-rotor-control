#ifndef MQTT_H
#define MQTT_H

#include <Arduino.h>

// MQTT client
// ***********
// Publishes the rotor state to an MQTT broker and accepts commands.
// Uses the MQTT client of ESP-IDF, which runs in its own task and
// reconnects on its own, so the main loop never blocks on the network.
//
// Topics, <base> is the configurable base topic:
//   <base>/status        "online" / "offline" (retained, last will)
//   <base>/state         JSON with the full rotor state (retained)
//   <base>/angle         Current angle in degrees (retained)
//   <base>/cmd           JSON command, same format as the web UI's ROTOR message:
//                        {"rotation": -1|0|1, "speed": 0..100,
//                         "target": deg, "useOverlap": bool, "useSmoothSpeed": bool}
//   <base>/set/target    Rotate to angle in degrees
//   <base>/set/rotate    "cw", "ccw" or "stop"
//   <base>/set/speed     Max speed 0..100 %
//   <base>/set/stop      Any payload stops the rotor
namespace Mqtt {
    struct Config {
        bool enabled = false;
        String host;
        uint16_t port = 1883;
        String user;
        String password;
        String topic;           // Base topic, empty -> default "rotorcontrol/<hostname>"
    };

    extern Config config;

    // => Load config from PREFS, call after Settings::loadConfig()
    void loadConfig();

    // => Start the client if enabled, call once WiFi is connected
    void begin();

    // => Publish state when it changed, call from main loop
    void loop();

    // => Apply new config, save it and restart the client from the main loop.
    // password == nullptr keeps the stored password, an empty string removes it.
    // Returns false if a value is invalid, nothing is changed then.
    bool setConfig(bool enabled, const String &host, uint16_t port,
                   const String &user, const String *password, const String &topic);

    // => Base topic in use
    String getBaseTopic();

    // => Is the client connected to the broker?
    bool isConnected();

    // => Send MQTT settings and connection state to web clients
    void sendSettings();
}

#endif //MQTT_H
