#ifndef PINS_H
#define PINS_H

#include <Arduino.h>
#include <ArduinoJson.h>

// Configuration of I/O pins
// *************************
// Pins are stored in PREFS and only applied at boot.
namespace Pins {

    // => Load stored pins and apply them.
    // Call first thing in setup(), before any pin is used.
    void init();

    // => Validate and store pins from message. Applied after reboot.
    void set(JsonVariantConst msg);

    // => Send stored pins to clients
    void send();
}

#endif //PINS_H
