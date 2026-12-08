#ifndef SETTINGS_H
#define SETTINGS_H

#include <Arduino.h>

namespace Settings {
    extern String settings_buffer;

    // Device configuration, stored in PREFS
    // Hostname used for DHCP/DNS and mDNS
    extern String hostname;
    // URL of the JSON file listing available firmware versions
    extern String firmware_url;

    // => Reserve message buffer
    void initBuffer();

    // => Load device configuration from PREFS, call early in setup()
    void loadConfig();

    // => Check hostname for RFC 1123 label rules (1-31 chars, a-z, 0-9, '-').
    // The Arduino core stores the hostname in a 32 byte buffer.
    bool isValidHostname(const String &name);

    // => Set and save hostname, takes effect after reboot
    bool setHostname(String name);

    // => Set and save firmware list URL, empty string restores default
    bool setFirmwareUrl(String url);

    // => Send general settings to clients
    void sendSettings();

    // => Send device configuration to clients
    void sendConfig();

    // => Send screen setting to clients
    void sendScreen();

    // => Send rotor settings to clients
    void sendRotorSettings();

    // => Send on-time to clients
    void sendBootTime();
}

#endif //SETTINGS_H
