#ifndef ROTCTLD_H
#define ROTCTLD_H

#include <Arduino.h>

// Hamlib rotctld network server
// *****************************
// TCP server speaking the network protocol of Hamlib's rotctld, so that
// Hamlib's NET rotctl backend (rotator model 2) and clients like gpredict,
// PstRotator or rotctl itself can control the rotor:
//   rotctl -m 2 -r <hostname>:4533
//
// Supported commands (short and long form, also with the extended response
// prefixes '+' or a separator character like ';'):
//   P / \set_pos <az> <el>   Rotate to azimuth, elevation is ignored
//   p / \get_pos             Current azimuth and elevation (always 0)
//   S / \stop                Stop the rotor
//   K / \park                Rotate to the park azimuth
//   M / \move <dir> <speed>  Manual rotation: 8 / LEFT / CCW, 16 / RIGHT / CW,
//                            speed 1 to 100 sets the max speed, -1 keeps it
//   R / \reset <n>           Stops the rotor
//   _ / \get_info            Model and firmware version
//   s / \get_status          Status flags (MOVING, MOVING_AZ, ...)
//   \dump_state              Protocol version and azimuth / elevation limits
//   q / Q / \quit            Close the connection
//
// The server is polled from the main loop, so commands are executed in the
// same task as the web UI's and need no locking.
namespace Rotctld {
    struct Config {
        bool enabled = false;
        uint16_t port = 4533;
        bool allow_control = true;  // false: only position and status queries
        float park_az = 0.0f;       // Azimuth for the park command
    };

    extern Config config;

    // => Load config from PREFS
    void loadConfig();

    // => Start the server if enabled, call once WiFi is connected
    void begin();

    // => Accept clients and handle their commands, call from main loop
    void loop();

    // => Apply new config, save it and restart the server from the main loop.
    // Returns false if a value is invalid, nothing is changed then.
    bool setConfig(bool enabled, uint16_t port, bool allow_control, float park_az);

    // => Number of connected clients
    uint8_t clientCount();

    // => Send rotctld settings and client count to web clients
    void sendSettings();
}

#endif //ROTCTLD_H
