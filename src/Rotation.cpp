#include <Arduino.h>
#include <driver/ledc.h>
#include <soc/gpio_sig_map.h>
#include <esp32-hal-matrix.h>

#include <globals.h>
#include <Rotation.h>
#include <Adafruit_ADS1X15.h>
#include <Timer.h>

#define ADC_ADDRESS 0x48
#define ADC_CHANNEL 0

// Calibration storage version, 2 = calibration voltages are ADC input voltages
#define CAL_PREFS_VERSION 2
// Fixed factor used by calibration storage version 1
#define LEGACY_VOLT_FACTOR 1.5f
// Default voltage divider: Rotor -- 100k -- ADC -- 35k -- GND
#define DEFAULT_DIVIDER_R1 100000.0f
#define DEFAULT_DIVIDER_R2 35000.0f

// PWM (LEDC) config for rotation pins
#define PWM_MODE LEDC_LOW_SPEED_MODE
#define PWM_TIMER LEDC_TIMER_0
#define PWM_RESOLUTION LEDC_TIMER_10_BIT
#define PWM_MAX_DUTY (1UL << 10)    // Full duty -> output is constant


namespace Rotor {

    // *****************************
    // Define Rotation class members
    // *****************************

    // PWM (LEDC) channels for rotation pins { CCW, CW }
    const ledc_channel_t pwm_channels[2] = {LEDC_CHANNEL_0, LEDC_CHANNEL_1};
    const uint8_t pwm_signals[2] = {LEDC_LS_SIG_OUT0_IDX, LEDC_LS_SIG_OUT1_IDX};

    // => Initialisation
    bool Rotation::init() {
        // Load PWM settings from PREFS
        rot_prefs.begin("rotPrefs", true);
        use_pwm = rot_prefs.getBool("usePWM", false);
        pwm_freq = rot_prefs.getUInt("pwmFreq", rot_pwm_freq);
        reverse_delay = rot_prefs.getUInt("revDelay", rot_reverse_delay);
        rot_prefs.end();
        if (reverse_delay > rot_reverse_delay_max) {
            reverse_delay = rot_reverse_delay;
        }
        if (pwm_freq < rot_pwm_freq_min || pwm_freq > rot_pwm_freq_max) {
            pwm_freq = rot_pwm_freq;
        }

        // Init rotation pins
        bool pins_ok = initPins();
        if (!pins_ok) {
            Serial.println("[Rotor] Failed to initialise rotation pins!");
        }

        // Init speed pin
        dacWrite(speed_pin, 0);

        // Init ADS1115
        // 16bit = 32768 values
        // GAIN_ONE: +/- 4.096V
        // -> 0.125 mV per ADC value
        adc.setGain(GAIN_ONE);
        if (!adc.begin(ADC_ADDRESS)) {
            Serial.println("[Rotor] Failed to initialise ADS1115!");
            ads_failed = true;
        }

        // Load calibration factors
        loadCalibration();

        return !ads_failed && pins_ok;
    }

    // => Configure PWM timer with given frequency
    bool Rotation::configPWMTimer(const uint32_t freq) {
        ledc_timer_config_t timer = {};
        timer.speed_mode = PWM_MODE;
        timer.duty_resolution = PWM_RESOLUTION;
        timer.timer_num = PWM_TIMER;
        timer.freq_hz = freq;
        // With 10 bits, the APB clock (80 MHz) can't go below 77 Hz
        // and REF_TICK (1 MHz) can't go above 976 Hz.
        timer.clk_cfg = freq < 100 ? LEDC_USE_REF_TICK : LEDC_USE_APB_CLK;
        return ledc_timer_config(&timer) == ESP_OK;
    }

    // => Attach rotation pins to PWM peripheral, rotor is stopped afterwards
    // The pins are active-low. The PWM output is inverted, so that a duty of 0
    // always results in a constant HIGH level (stopped).
    bool Rotation::initPins() {
        // Make sure pins are HIGH (stopped) until PWM takes over
        for (uint8_t dir = 0; dir < 2; ++dir) {
            pinMode(rot_pins[dir], OUTPUT);
            digitalWrite(rot_pins[dir], HIGH);
        }

        if (!configPWMTimer(pwm_freq)) { return false; }

        for (uint8_t dir = 0; dir < 2; ++dir) {
            ledc_channel_config_t channel = {};
            channel.gpio_num = rot_pins[dir];
            channel.speed_mode = PWM_MODE;
            channel.channel = pwm_channels[dir];
            channel.intr_type = LEDC_INTR_DISABLE;
            channel.timer_sel = PWM_TIMER;
            channel.duty = 0;
            channel.hpoint = 0;
            channel.flags.output_invert = 1;
            if (ledc_channel_config(&channel) != ESP_OK) { return false; }
        }
        stopRotor();
        return true;
    }

    // => Write current state to rotation pins, pins_mutex must be locked
    void Rotation::applyPins() {
        // Map 0% - 100% speed to min. duty - 100% duty
        uint32_t percent = rot_pwm_min_duty + (100 - rot_pwm_min_duty) * pwm_speed / 100;
        uint32_t active_duty = PWM_MAX_DUTY * percent / 100;

        for (int8_t dir = 0; dir < 2; ++dir) {
            bool is_active = dir == active_dir;
            bool is_pwm = is_active && use_pwm;

            ledc_set_duty(PWM_MODE, pwm_channels[dir], is_pwm ? active_duty : 0);
            ledc_update_duty(PWM_MODE, pwm_channels[dir]);

            // A new duty is only applied at the end of a PWM period, which is too slow for
            // stopping at low frequencies. So only connect the PWM signal to a pin while it's
            // needed. Otherwise the pin is a regular output and reacts immediately.
            if (is_pwm) {
                pinMatrixOutAttach(rot_pins[dir], pwm_signals[dir], true, false);
            } else {
                digitalWrite(rot_pins[dir], is_active ? LOW : HIGH);
                pinMatrixOutDetach(rot_pins[dir], false, false);
            }
        }
    }

    // Calibration
    // ===========

    // => Save calibration factors to PREFS
    void Rotation::saveCalibration() {
        cal_prefs.begin("calPrefs", false);
        cal_prefs.clear();
        cal_prefs.putFloat("u1", calibration.u1);
        cal_prefs.putFloat("u2", calibration.u2);
        cal_prefs.putFloat("a1", calibration.a1);
        cal_prefs.putFloat("a2", calibration.a2);
        cal_prefs.putFloat("offset", calibration.offset);
        cal_prefs.putFloat("r1", divider.r1);
        cal_prefs.putFloat("r2", divider.r2);
        cal_prefs.putUChar("calVer", CAL_PREFS_VERSION);
        cal_prefs.end();
    }

    // => Load calibration factors from PREFS and apply, create storage if it doesn't already exist.
    void Rotation::loadCalibration() {
        bool prefs_exists = cal_prefs.begin("calPrefs", true);
        // Calibration voltages are ADC input voltages
        calibration.u1 = cal_prefs.getFloat("u1", 0.2113f);
        calibration.u2 = cal_prefs.getFloat("u2", 2.73f);
        calibration.a1 = cal_prefs.getFloat("a1", 30.0f);
        calibration.a2 = cal_prefs.getFloat("a2", 445.0f);
        calibration.offset = cal_prefs.getFloat("offset", 0.0f);
        divider.r1 = cal_prefs.getFloat("r1", DEFAULT_DIVIDER_R1);
        divider.r2 = cal_prefs.getFloat("r2", DEFAULT_DIVIDER_R2);
        uint8_t cal_version = cal_prefs.getUChar("calVer", 1);
        cal_prefs.end();

        // Version 1 stored calibration voltages multiplied by a fixed
        // factor of 1.5. Convert them once to ADC input voltages.
        bool migrated = false;
        if (prefs_exists && cal_version < 2) {
            calibration.u1 /= LEGACY_VOLT_FACTOR;
            calibration.u2 /= LEGACY_VOLT_FACTOR;
            migrated = true;
            Serial.println("[Rotor] Migrated calibration to ADC input voltages.");
        }

        applyCalibration();
        if (!prefs_exists || migrated) {
            saveCalibration();
        }
    }

    // => Calculate gradient and offset from calibration factors
    void Rotation::applyCalibration() {
        calibration.d_grad = (calibration.a2 - calibration.a1) / (calibration.u2 - calibration.u1);
        calibration.u_0 = calibration.a1 - ((calibration.a2 - calibration.a1) / (calibration.u2 - calibration.u1) * calibration.u1);
    }

    // => Set calibration factors and apply and save
    void Rotation::calibrate(const float u1, const float u2,
                             const float a1, const float a2) {
        calibration.u1 = u1;
        calibration.u2 = u2;
        calibration.a1 = a1;
        calibration.a2 = a2;
        applyCalibration();
        saveCalibration();
    }


    // => Factor from ADC input voltage to rotor voltage
    float Rotation::getDividerFactor() const {
        if (divider.r2 <= 0.0f) {
            return 1.0f;
        }
        return (divider.r1 + divider.r2) / divider.r2;
    }

    // => Set voltage divider resistor values and save
    bool Rotation::setDivider(const float r1, const float r2) {
        if (r1 < 0.0f || r2 <= 0.0f) {
            return false;
        }
        divider.r1 = r1;
        divider.r2 = r2;
        saveCalibration();
        return true;
    }


    // Values
    // ======

    // => Set constant angle-offset and save calibration
    void Rotation::setAngleOffset(const float offset) {
        calibration.offset = offset;
        saveCalibration();
    }

    // => Return wether starting in given direction must wait for the reverse delay, pins_mutex must be locked
    bool Rotation::mustWaitForReverse(const int8_t dir) const {
        return last_dir >= 0 && last_dir != dir && (millis() - stop_ms) < reverse_delay;
    }

    // => Start rotation in given direction.
    // If the rotor turned the other way just before, the pins stay off until
    // the reverse delay has passed. The rotation is then started from loop().
    void Rotation::startRotation(const uint8_t dir) {
        std::lock_guard<std::mutex> lock(pins_mutex);
        if (active_dir == (int8_t) dir) {
            pending_dir = -1;
            return;
        }

        // Switching directly from one direction to the other: stop first
        if (active_dir >= 0) {
            last_dir = active_dir;
            stop_ms = millis();
            active_dir = -1;
            applyPins();
        }

        if (mustWaitForReverse(dir)) {
            pending_dir = dir;
            if (verbose) {
                Serial.print("[Rotor] Reverse delay, waiting ");
                Serial.print(reverse_delay - (millis() - stop_ms));
                Serial.println(" ms before changing direction.");
            }
            return;
        }
        pending_dir = -1;
        active_dir = dir;
        applyPins();
    }

    // => Stop rotor
    void Rotation::stopRotor() {
        std::lock_guard<std::mutex> lock(pins_mutex);
        pending_dir = -1;
        if (active_dir >= 0) {
            last_dir = active_dir;
            stop_ms = millis();
        }
        active_dir = -1;
        applyPins();
    }

    // => Energize a pending rotation once the reverse delay has passed
    void Rotation::loop() {
        if (pending_dir < 0) { return; }
        std::lock_guard<std::mutex> lock(pins_mutex);
        if (pending_dir >= 0 && !mustWaitForReverse(pending_dir)) {
            active_dir = pending_dir;
            pending_dir = -1;
            applyPins();
        }
    }

    // => Set reverse delay in ms and save setting
    bool Rotation::setReverseDelay(const uint32_t delay_ms) {
        if (delay_ms > rot_reverse_delay_max) { return false; }
        if (delay_ms == reverse_delay) { return true; }
        reverse_delay = delay_ms;
        rot_prefs.begin("rotPrefs", false);
        rot_prefs.putUInt("revDelay", delay_ms);
        rot_prefs.end();
        return true;
    }

    // => Enable / disable speed control via PWM on rotation pins and save setting
    void Rotation::setUsePWM(const bool enable) {
        {
            std::lock_guard<std::mutex> lock(pins_mutex);
            if (enable == use_pwm) { return; }
            use_pwm = enable;
            applyPins();
        }
        rot_prefs.begin("rotPrefs", false);
        rot_prefs.putBool("usePWM", enable);
        rot_prefs.end();
    }

    // => Set PWM frequency in Hz and save setting
    bool Rotation::setPWMFreq(const uint32_t freq) {
        if (freq < rot_pwm_freq_min || freq > rot_pwm_freq_max) { return false; }
        {
            std::lock_guard<std::mutex> lock(pins_mutex);
            if (freq == pwm_freq) { return true; }
            if (!configPWMTimer(freq)) {
                // Go back to previous frequency
                configPWMTimer(pwm_freq);
                return false;
            }
            pwm_freq = freq;
        }
        rot_prefs.begin("rotPrefs", false);
        rot_prefs.putUInt("pwmFreq", freq);
        rot_prefs.end();
        return true;
    }

    // => Set speed (0% to 100%) via PWM on rotation pins
    void Rotation::setSpeedPWM(const uint8_t speed) {
        std::lock_guard<std::mutex> lock(pins_mutex);
        pwm_speed = speed > 100 ? 100 : speed;
        applyPins();
    }

    // => Set DAC voltage on speed pin
    void Rotation::setSpeedDAC(const uint8_t speed) const {
        if (speed == 0) {
            dacDisable(speed_pin);
        } else {
            dacWrite(speed_pin, (uint8_t) std::round(speed * 2.55f));
        }
    }

    // => Get current raw ADC value
    uint16_t Rotation::getADCValue() {
        update();
        return last_adc_value;
    }

    // => Get current ADC voltage
    float Rotation::getADCVolts() {
        update();
        return last_adc_volts;
    }

    // => Get rotor's current azimuth angle, a new value is pulled from ADC
    float Rotation::getAngle() {
        update();
        return last_angle;
    }

    // => Read ADC and update last rotor position values
    void Rotation::update() {
        if (!ads_failed) {
            // Read ADC and compute volts
            last_adc_value = adc.readADC_SingleEnded(ADC_CHANNEL);
            last_ms = millis();
            last_adc_volts = adc.computeVolts(last_adc_value);

            // Calculate angle using calibration
            last_angle = calibration.d_grad * last_adc_volts
                       + calibration.u_0 + calibration.offset;
        }
    }
}
