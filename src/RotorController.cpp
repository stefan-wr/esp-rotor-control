#include <Arduino.h>
#include <math.h>
#include <Preferences.h>

#include <globals.h>
#include <Rotation.h>
#include <RotorMessenger.h>
#include <RotorController.h>
#include <RotorSocket.h>        // Exposes Global: websocket


namespace Rotor {
    const String directions[2] = {"CCW", "CW"};

    // ******************************
    // Define RotorController members
    // ******************************

    // => Initialisation, called from setup()
    bool RotorController::init() {
        bool rotorInitSuccess = rotor.init();

        // Restore max speed from PREFS
        loadMaxSpeed();
        setCurrentSpeed(max_speed);

        rotor.update();

        // Init variables for calculating angular speed
        previous.last_angle = rotor.last_angle;
        previous.last_ms = rotor.last_ms;
        auto_rot.timer.changeInterval(auto_rot.timeout);
        auto_rot.counterTimer.changeInterval(auto_rot.counter_interval);

        messenger.rotor_ptr = this;     // Messenger gets pointer to this instance
        return rotorInitSuccess;
    }

    // --------
    // Commands
    // --------

    // => Start rotating in given direction, distribute new state to clients
    void RotorController::startRotation(const uint8_t dir) {
        if (!is_rotating) {
            direction = dir;
            is_rotating = true;
            rotor.startRotation(direction);
            messenger.sendLastRotation(false);
            if (verbose) {
                Serial.print("[Rotor] Started rotation (");
                Serial.print(directions[dir]);
                Serial.println(").");
            }
        } else {
            if (verbose) { Serial.println("[Rotor] Can't start rotation, already rotating."); }
        }
    }

    // => Stop rotor, distribute new state to clients
    void RotorController::stop(const bool distribute) {
        rotor.stopRotor();
        if (is_rotating) {
            is_rotating = false;
            is_auto_rotating = false;

            // If active, disable speed ramp and reset speed
            if (smooth_speed_active) {
                smooth_speed_active = false;
                setCurrentSpeed(max_speed);
            }

            // Distribute to clients
            if (distribute) {
                messenger.sendLastRotation(false);
            }

            if (verbose) { Serial.println("[Rotor] Stopped rotation."); }
        } else {
            if (verbose) { Serial.println("[Rotor] Is already stationary."); }
        }
    }

    // => Set max rotor speed, distribute new state to clients
    void RotorController::setMaxSpeed(const uint8_t spd) {
        bool has_changed = spd != max_speed;
        max_speed = spd;
        messenger.sendSpeed();

        // Only set speed if smooth speed is currently not active
        if (!smooth_speed_active) {
            setCurrentSpeed(max_speed);
        }

        if (verbose) { 
            Serial.print("[Rotor] Set max speed (");
            Serial.print(max_speed);
            Serial.println(" %)."); 
        }

        if (has_changed) {
            saveMaxSpeed();
        }
    }

    // => Save max speed to PREFS
    void RotorController::saveMaxSpeed() const {
        Preferences prefs;
        prefs.begin("ctrlPrefs", false);
        prefs.putUChar("maxSpeed", max_speed);
        prefs.end();
    }

    // => Load max speed from PREFS
    void RotorController::loadMaxSpeed() {
        Preferences prefs;
        prefs.begin("ctrlPrefs", true);
        max_speed = prefs.getUChar("maxSpeed", 0);
        prefs.end();
        if (max_speed > 100) { max_speed = 100; }
    }

    // => Set current rotor speed, do not distribute
    void RotorController::setCurrentSpeed(const uint8_t spd) {
        current_speed = spd;
        if (rotor.getUsePWM()) {
            rotor.setSpeedPWM(current_speed);
        } else {
            rotor.setSpeedDAC(current_speed);
        }
    }

    // => Enable / disable speed control via PWM on rotation pins
    void RotorController::setUsePWM(const bool enable) {
        rotor.setUsePWM(enable);

        // Turn off DAC, speed is now controlled on the rotation pins only
        if (enable) {
            rotor.setSpeedDAC(0);
        }

        // Apply speed to the newly selected output
        setCurrentSpeed(smooth_speed_active ? current_speed : max_speed);

        if (verbose) {
            Serial.print("[Rotor] Speed control via ");
            Serial.println(enable ? "PWM." : "DAC.");
        }
    }

    // => Set PWM frequency in Hz
    void RotorController::setPWMFreq(const uint32_t freq) {
        bool success = rotor.setPWMFreq(freq);
        if (verbose) {
            Serial.print(success ? "[Rotor] Set PWM frequency: " : "[Rotor] PWM frequency rejected: ");
            Serial.print(freq);
            Serial.println(" Hz.");
        }
    }

    // => Set reverse delay in ms
    void RotorController::setReverseDelay(const uint32_t delay_ms) {
        bool success = rotor.setReverseDelay(delay_ms);
        if (verbose) {
            Serial.print(success ? "[Rotor] Set reverse delay: " : "[Rotor] Reverse delay rejected: ");
            Serial.print(delay_ms);
            Serial.println(" ms.");
        }
    }

    // => Set calibration, distribute new state to clients
    void RotorController::setCalibration(const float u1, const float u2,
                                         const float a1, const float a2) {
        rotor.calibrate(u1, u2, a1, a2);
        messenger.sendCalibration();
        if (verbose) {
            Serial.print("[Rotor] Set calibration: ");
            Serial.print(u1, 4); Serial.print(" V | ");
            Serial.print(u2, 4); Serial.print(" V | ");
            Serial.print(a1, 2); Serial.print("° | ");
            Serial.print(a2, 2); Serial.println("°.");
        }
    }

    // => Set angle-offset, distribute new state to clients
    void RotorController::setAngleOffset(const int offset) {
        rotor.setAngleOffset(offset);
        messenger.sendCalibration();
        if (verbose) {
            Serial.print("[Rotor] Set angle offset: ");
            Serial.print(offset);
            Serial.println("°.");
        }
    }

    // => Set voltage divider resistor values in Ohm
    void RotorController::setDivider(const float r1, const float r2) {
        if (!rotor.setDivider(r1, r2)) {
            Serial.println("[Rotor] Error: Invalid voltage divider values.");
        } else if (verbose) {
            Serial.print("[Rotor] Set voltage divider: R1 = ");
            Serial.print(r1, 0); Serial.print(" Ohm | R2 = ");
            Serial.print(r2, 0); Serial.println(" Ohm.");
        }
        messenger.sendCalibration();
    }

    // => Auto-rotate to to given angle.
    // If use_overlap is true -> choose shortest path to angle, include overlap region.
    // If use_smooth_speed is true -> ramp up/down speed when starting/stopping auto-rotating
    // **************************************************************************************
    void RotorController::rotateTo(const float target_angle,
                                   const bool use_overlap,
                                   const bool use_smooth_speed) {
        // Stop previous rotation
        stop();

        // Determine shortest direction to target
        int overlap_border = auto_rot.max_angle - 360;
        float current_angle = rotor.getAngle();
        float distance = target_angle - current_angle;
        
        // Target angle is in overlap region (from 0° to overlapBorder)
        // -> this means it's possible to reach it with +360°, too.
        if (use_overlap && target_angle <= overlap_border) {
            // If distance is less than -180° (absolute distance > 180) -> flip it.
            if (distance < -180.0f) {
                distance += 360.0f;
            }
        }

        // Absolute distance
        float abs_distance = abs(distance);

        // Do nothing if distance to target is too small
        if (abs_distance < auto_rot.min_distance) {
            if (verbose) {
                Serial.print("[Rotor] Auto-rotation request denied. Target too close to current position.");
            }
            return;
        }
    	
        // Choose rotation direction
        int target_dir = (distance > 0) ? +1 : 0;

        // Set up speed ramp if enabled
        if (use_smooth_speed) {
            smooth_speed_active = true;
            speed_ramp.start_angle = current_angle;

            if (abs_distance < speed_ramp.min_distance) {
                // Scale down max speed for shorter distances using a sin-function
                speed_ramp.speed_distance_factor = sin(abs_distance / speed_ramp.min_distance * M_PI_2);
                speed_ramp.ramp_distance = abs_distance / 2.0f;
            } else {
                // Use max speed
                speed_ramp.speed_distance_factor = 1.0f;
                speed_ramp.ramp_distance = speed_ramp.min_distance / 2.0f;
            }
        } else {
            smooth_speed_active = false;
        }

        // Serial output
        if (verbose) {
            Serial.print("[Rotor] Auto-rotation request: Target: ");
            Serial.print(target_angle, 1);
            Serial.print("° | Computed target: " );
            Serial.print(current_angle + distance);
            Serial.print("° | Direction: ");
            Serial.print(directions[target_dir]);
            Serial.print(" | Use OL: ");
            Serial.print(use_overlap);
            Serial.print(" | Smooth speed: ");
            Serial.print(use_smooth_speed);
            if (use_smooth_speed) {
                Serial.print(" | Max speed: ");
                Serial.print(speed_ramp.speed_distance_factor * 100);
                Serial.print("%");
            }
            Serial.println();
        }

        // Start auto rotation
        auto_rotation_target = current_angle + distance;
        auto_rot.timer.reset();
        auto_rot.timer.start();
        auto_rot.timeout_counter = 0;
        if (use_smooth_speed) {
            // Already start with ramp speed, don't wait for first ramp update
            setCurrentSpeed(getSmoothSpeed());
        }
        is_auto_rotating = true;
        startRotation(target_dir);
    }

    // => Stop auto rotation if target has been reached.
    // To be called continously from main loop during auto rotation.
    // If angular-speed is zero 3s into auto-rotation, start 3s timeout.
    // *****************************************************************
    void RotorController::watchAutoRotation() {
        // Rotor is still waiting for the reverse delay: don't start the stall timeout yet
        if (rotor.isReversePending()) {
            auto_rot.timer.reset();
            auto_rot.timer.start();
            auto_rot.timeout_counter = 0;
            return;
        }

        // Target reached
        if ((direction == 0 && rotor.last_angle <= auto_rotation_target + auto_rot.tolerance) ||
            (direction == 1 && rotor.last_angle >= auto_rotation_target - auto_rot.tolerance)) {
            stop();
            if (verbose) {
                Serial.print("[Rotor] Auto-rotation target (");
                Serial.print(auto_rotation_target);
                Serial.print("°) reached with: ");
                Serial.print(rotor.getAngle());
                Serial.println("°.");
            }

        // Initially, wait 4s -> then check if rotor stopped before reaching target.
        } else if (!angular_speed && (auto_rot.timer.passed() || (auto_rot.timeout_counter && auto_rot.counterTimer.passed()))) {
            auto_rot.timeout_counter++;

            // Stop rotation if rotor was checked to be stationary 4-times in a row
            if (auto_rot.timeout_counter >= 4) {
                stop();
                if (verbose) {
                    Serial.println("[Rotor] Auto-rotation aborted. Rotor stopped before reaching target.");
                }
            }

        // Reset stationary counter if angular speed is not zero  
        } else if (angular_speed && auto_rot.timeout_counter > 0) {
            auto_rot.timeout_counter = 0;
        }
    }

    // => Set smooth speed.
    // To be called continously from main loop if speed ramp is active
    // ***************************************************************
    void RotorController::watchSmoothSpeedRamp() {
        uint8_t new_speed = getSmoothSpeed();

        if (new_speed != current_speed) {
            setCurrentSpeed(new_speed);

            // Serial output
            if (verbose) {
                Serial.print("[Rotor] Speed (");
                Serial.printf("%3d", new_speed);
                Serial.print("%) | Distances: ");
                Serial.printf("%5.1f", abs(rotor.last_angle - speed_ramp.start_angle));
                Serial.print(" <-+-> ");
                Serial.printf("%5.1f\n\r", abs(rotor.last_angle - auto_rotation_target));
            }
        }    
    }

    // => Get current speed when ramping up/down speed
    // ***********************************************
    int RotorController::getSmoothSpeed() const {
        // Max speed is already 0
        if (max_speed == 0) { return max_speed; }

        // Distances
        float distance_to_start = abs(rotor.last_angle - speed_ramp.start_angle);
        float distance_to_target = abs(rotor.last_angle - auto_rotation_target);

        // Set speed multiplication factor
        float speed_ramp_factor;
        if (distance_to_start == 0.0f || distance_to_target == 0.0f) {
            // If any distance = 0 => speed = 0
            speed_ramp_factor = 0.0f;
        } else if (distance_to_start < speed_ramp.ramp_distance) {
            // Ramping up
            float x = distance_to_start / speed_ramp.ramp_distance;
            speed_ramp_factor = getSpeedRampFactor(x, speed_ramp.gradient);
        } else if (distance_to_target < speed_ramp.ramp_distance) {
            // Ramping down
            float x = distance_to_target / speed_ramp.ramp_distance;
            speed_ramp_factor = getSpeedRampFactor(x, speed_ramp.gradient);
        } else {
            // Constant speed
            speed_ramp_factor = 1.0f;
        }
        return (uint8_t) (max_speed * speed_ramp_factor * speed_ramp.speed_distance_factor);
    }

    // => Get smooth speed scaling factor, using tanh
    // https://math.stackexchange.com/questions/846743/example-of-a-smooth-step-function-that-is-constant-below-0-and-constant-above/846747#846747
    float RotorController::getSpeedRampFactor(const float x, const float gradient) const {
        return (0.5f * (1.0f + std::tanh(((2 * x - 1.0f) * gradient) / (std::sqrt((1.0f - x) * x)))));
    }

    // => Update rotor values from ADC and calculate angular speed
    // ***********************************************************
    void RotorController::update(bool with_angular_speed) {
        rotor.update();

        // Calculate angular speed
        if (with_angular_speed && rotor.getADCStatus()) {
            float new_angular_speed = (rotor.last_angle - previous.last_angle) 
                                    / (rotor.last_ms - previous.last_ms) * 1000.0f;
            
            // Exponential moving average
            new_angular_speed = (0.5f * new_angular_speed) + (0.5f * angular_speed);

            if (abs(new_angular_speed) <= 0.1f) {
                angular_speed = 0.0f;
            } else {
                angular_speed = new_angular_speed;
            }

            // Set previous values for next calculation
            previous.last_angle = rotor.last_angle;
            previous.last_ms = rotor.last_ms;
        }
    }
}

Rotor::RotorController rotor_ctrl;
