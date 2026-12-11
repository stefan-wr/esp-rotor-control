#ifndef ROTATION_H
#define ROTATION_H

#include <Arduino.h>
#include <Adafruit_ADS1X15.h>
#include <Preferences.h>
#include <mutex>


namespace Rotor {

    // Rotor Rotation Class
    // ********************
    // Handles the I/O stuff and calibration of the real rotor
    class Rotation {
    private:
        // ADC configuration
        Adafruit_ADS1115 adc;
        bool ads_failed = false;

        // PREFS for calibration parameters
        Preferences cal_prefs;

        // PREFS for rotor settings
        Preferences rot_prefs;

        // State of the rotation pins. Guarded by a mutex, because it's changed from both
        // the main loop (speed ramp) and the webserver task (start / stop commands).
        std::mutex pins_mutex;
        int8_t active_dir = -1;     // -1: stopped, 0: CCW, 1: CW
        bool use_pwm = false;       // Control speed via PWM on rotation pins
        uint8_t pwm_speed = 0;      // 0% to 100%
        uint32_t pwm_freq = 0;      // in Hz

        // Reverse delay: min. pause with motor off before energizing the opposite direction
        uint32_t reverse_delay = 0;     // in ms
        int8_t last_dir = -1;           // Direction of the last rotation, -1: none since boot
        unsigned long stop_ms = 0;      // millis() when the last rotation was stopped
        int8_t pending_dir = -1;        // Direction waiting for the reverse delay to pass, -1: none

        // => Return wether starting in given direction must wait for the reverse delay, pins_mutex must be locked
        bool mustWaitForReverse(const int8_t dir) const;

        // => Configure PWM timer with given frequency
        bool configPWMTimer(const uint32_t freq);

        // => Attach rotation pins to PWM peripheral, rotor is stopped afterwards
        bool initPins();

        // => Write current state to rotation pins, pins_mutex must be locked
        void applyPins();

        // => Save calibration factors to PREFS
        void saveCalibration();        

        // => Load calibration factors from PREFS and apply
        void loadCalibration();

        // => Calculate gradient and offset from calibration factors
        void applyCalibration();

    public:
        // Last rotor values
        unsigned long last_ms = 0.0;
        uint16_t last_adc_value = 0;
        float last_adc_volts = 0.0;
        float last_angle = 0.0;
        
        // Calibration parameters
        struct {
            float u1, u2, a1, a2;
            float d_grad, u_0;
            float offset;
        } calibration;

        // Voltage divider in front of the ADC input:
        // Rotor --- R1 --- ADC input --- R2 --- GND
        // Values in Ohm. With r1 = 0 the ADC voltage equals the rotor voltage.
        struct {
            float r1, r2;
        } divider;

        // => Factor from ADC input voltage to rotor voltage, (R1 + R2) / R2
        float getDividerFactor() const;

        // => Rotor voltage before the divider, from the last ADC reading
        float getRotorVolts() const { return last_adc_volts * getDividerFactor(); }

        // => Set voltage divider resistor values and save
        bool setDivider(const float r1, const float r2);

        // Default construcutor
        Rotation() {};

        // => Initialistion, call from setup()
        bool init();

        // => Set calibration factors and apply and save
        void calibrate(const float u1, const float u2,
                       const float a1, const float a2);

        // => Set constant angle-offset and save calibration
        void setAngleOffset(const float offset);

        // => Return ADC status
        bool getADCStatus() { return !ads_failed; }

        // => Get current raw ADC value
        uint16_t getADCValue();

        // => Get current ADC voltage
        float getADCVolts();

        // => Get current rotor's azimuth angle, a new value is pulled from ADC
        float getAngle();

        // => Start rotation in given direction
        void startRotation(const uint8_t dir);

        // => Stop rotor
        void stopRotor();

        // => Enable / disable speed control via PWM on rotation pins and save setting
        void setUsePWM(const bool enable);

        // => Return wether speed is controlled via PWM on rotation pins
        bool getUsePWM() const { return use_pwm; }

        // => Set PWM frequency in Hz and save setting.
        // Returns false if frequency is out of range or could not be applied.
        bool setPWMFreq(const uint32_t freq);

        // => Get PWM frequency in Hz
        uint32_t getPWMFreq() const { return pwm_freq; }

        // => Set speed (0% to 100%) via PWM on rotation pins.
        // Only affects the pins if PWM is enabled and the rotor is rotating.
        void setSpeedPWM(const uint8_t speed);

        // => Set reverse delay in ms and save setting.
        // Returns false if the delay is out of range.
        bool setReverseDelay(const uint32_t delay_ms);

        // => Get reverse delay in ms
        uint32_t getReverseDelay() const { return reverse_delay; }

        // => Return wether a started rotation is waiting for the reverse delay to pass
        bool isReversePending() const { return pending_dir >= 0; }

        // => Energize a pending rotation once the reverse delay has passed.
        // To be called continously from main loop.
        void loop();

        // => Set DAC voltage on speed pin
        void setSpeedDAC(const uint8_t speed) const;

        // => Read ADC and update last rotor position values
        void update();        
    };
}

#endif //ROTATION_H
