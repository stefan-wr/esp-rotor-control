import { computed, reactive } from 'vue';
import { defineStore } from 'pinia';
import { useStorage } from '@vueuse/core';

import { useUmbrellaStore } from './umbrella.js';
import { useAuthStore } from './auth.js';

export const useSettingsStore = defineStore('settings', () => {
    const umbrellaStore = useUmbrellaStore();
    const authStore = useAuthStore();

    // Allowed range of PWM frequency in Hz (see globals.h)
    const pwmFreqMin = 5;
    const pwmFreqMax = 20000;

    // Allowed range of reverse delay in ms (see globals.h)
    const reverseDelayMin = 0;
    const reverseDelayMax = 30000;

    // Allowed I/O pins for each function, keep in sync with firmware (Pins.cpp)
    // ESP32-WROOM-32 (DevKit V4). Never used: 1, 3 (serial), 6 - 11 (flash),
    // 12 (flash voltage strapping), 36, 39 (spurious interrupts with WiFi).
    const rotPins = [16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33];
    const generalPins = [4, 5, 13, 14, 15, ...rotPins].sort((a, b) => a - b);
    const allowedPins = {
        ccw: rotPins,
        cw: rotPins,
        speed: [25, 26],
        sda: generalPins,
        scl: generalPins,
        led: [2, ...generalPins],
        button: [0, ...generalPins, 34, 35]
    };

    // Notes shown next to pins with restrictions (i18n keys in settings.pins.notes)
    const pinNotes = {
        0: 'boot',
        2: 'strapping',
        5: 'strapping',
        15: 'strapping',
        34: 'inputOnly',
        35: 'inputOnly'
    };

    // Max allowed number of favorites
    const maxFavorites = 10;

    // **********************
    //    State, Reactives
    // **********************

    // Calibration parameters
    const calibration = reactive({
        u1: 0.0,
        u2: 0.0,
        a1: 0.0,
        a2: 0.0,
        offset: 0.0,
        r1: 100000,  // Voltage divider, Rotor -- R1 -- ADC input
        r2: 35000    // Voltage divider, ADC input -- R2 -- GND
    });

    // Factor from ADC input voltage to rotor voltage, (R1 + R2) / R2
    const dividerFactor = computed(() => {
        if (!(calibration.r2 > 0)) {
            return 1.0;
        }
        return (calibration.r1 + calibration.r2) / calibration.r2;
    });

    // Favorites [{id, name, angle},...]
    const favorites = reactive({
        array: [],
        sortedBy: 'id'
    });

    // Rotor lock
    const lock = reactive({
        isLocked: false,
        by: '',
        name: useStorage('lock-name', '')
    });

    // New firmware file
    const firmware = reactive({
        file: null,
        name: '--',
        size: 0,    // Bytes
        md5: ''
    })

    // I/O pins, stored on the controller and applied after reboot
    const pins = reactive({
        ccw: null,
        cw: null,
        speed: null,
        sda: null,
        scl: null,
        led: null,
        button: null,
        rebootRequired: false
    });

    // Other settings
    const settings = reactive({
        espID: '--',
        version: '--',
        ssid: '--',
        rssi: '--',
        hasScreen: false,
        useScreen: false,
        adcOk: null,
        usePWM: false,
        pwmFreq: 1000,
        reverseDelay: 1000,
        md5: '--',
        bootMinutes: '1786',
        hostname: '',
        firmwareUrl: '',
        mqttEnabled: false,
        mqttHost: '',
        mqttPort: 1883,
        mqttUser: '',
        mqttHasPassword: false,
        mqttTopic: '',
        mqttBaseTopic: '',
        mqttConnected: false,
        rotctldEnabled: false,
        rotctldPort: 4533,
        rotctldControl: true,
        rotctldParkAz: 0,
        rotctldClients: 0,
        rotctldListening: false
    });

    // Default URL of the list of available firmware versions
    const defaultFirmwareUrl = 'https://www.wraase.de/rotorcontrol/firmwares.json';

    // *************
    //    Getters
    // *************

    // Max number of favorites reached?
    const hasMaxFavorites = computed(() => {
        return favorites.array.length >= maxFavorites;
    });

    // Is rotor locked by someone else, or may this user not rotate?
    const isLockedByElse = computed(() => {
        if (!authStore.canRotate || (lock.isLocked && lock.name !== lock.by)) {
            return true;
        } else {
            return false;
        }
    });

    // Get calibration JSON message
    function getCalibrationMsg(a1_value, u1_value, a2_value, u2_value) {
        const cal = {
            a1: a1_value,
            a2: a2_value,
            u1: u1_value,
            u2: u2_value
        };
        return JSON.stringify(cal);
    }

    // Get voltage divider JSON message
    function getDividerMsg(r1_value, r2_value) {
        return JSON.stringify({ r1: r1_value, r2: r2_value });
    }

    // Get favorites JSON message, use unreffed copy sorted by ID
    const getFavoritesMsg = computed(() => {
        let copy = JSON.parse(JSON.stringify(favorites.array));
        copy.sort((a, b) => {
            return a.id - b.id;
        });
        return JSON.stringify(copy);
    });

    // Get lock JSON message
    const getLockMsg = computed(() => {
        return JSON.stringify(lock, ['isLocked', 'by']);
    });
    
    // Get screen JSON message
    const getScreenMsg = computed(() => {
        return JSON.stringify(settings, ['useScreen']);
    });

    // Get rotor settings JSON message
    const getRotorSettingsMsg = computed(() => {
        return JSON.stringify(settings, ['usePWM']);
    });

    // Get PWM frequency JSON message
    const getPWMFreqMsg = computed(() => {
        return JSON.stringify(settings, ['pwmFreq']);
    });

    // Get reverse delay JSON message
    const getReverseDelayMsg = computed(() => {
        return JSON.stringify(settings, ['reverseDelay']);
    });

    // Is reverse delay (in ms) valid?
    function isValidReverseDelay(delay) {
        return Number.isInteger(delay) && delay >= reverseDelayMin && delay <= reverseDelayMax;
    }

    // Is PWM frequency valid?
    function isValidPWMFreq(freq) {
        return Number.isInteger(freq) && freq >= pwmFreqMin && freq <= pwmFreqMax;
    }

    // Is I/O pin allowed for given function and not used by any other function?
    function isValidPin(newPins, name) {
        const isDuplicate = Object.keys(allowedPins).some(
            (other) => other !== name && newPins[other] === newPins[name]
        );
        return !isDuplicate && allowedPins[name].includes(newPins[name]);
    }

    // Get site of selected firmware in KBytes
    const getFirmwareKBytes = computed(() => {
        if (firmware.size == 0) {
            return 0;
        } else {
            return (firmware.size / 1024).toFixed(0);
        }
    })

    // Is firmware valid?
    const isFirmwareValid = computed(() => {
        if (
            firmware.name === '--' ||
            firmware.name.split('.').pop() !== 'bin' ||
            firmware.size === 0 ||
            firmware.size > 1638400 ||  // MAX_FIRMWARE_SIZE in Firmware.cpp
            firmware.md5 === '' ||
            firmware.md5.length !== 32
            ) {
            return false;
        }
        return true;
    });

    // Get human readable on-time string
    const getOnTimeHumanized = computed(() => {
        if (settings.bootMinutes === '--') {
            return null
        }
        const bootMinutes = Number(settings.bootMinutes)
        return {
            'days': Math.floor(bootMinutes / 1440),
            'hours': Math.floor((bootMinutes % 1440) / 60),
            'minutes': Math.floor(bootMinutes % 60)
        }  
    })

    // *************
    //    Actions
    // *************

    // Favorites
    // ---------

    // Test wether a given array is a valid array of favorites
    function isValidFavoritesArray(array) {
        // Check for array
        if (!Array.isArray(array)) {
            return false;
        }

        // Array is too long
        if (array.length > maxFavorites) {
            return false;
        }

        // Check for properties
        for (let item of array) {
            for (let prop of ['id', 'name', 'angle']) {
                if (!Object.hasOwn(item, prop)) {
                    return false;
                }
            }
        }

        return true;
    }

    // Add a new favorite if max number of favorites has not been reached
    function addFavorite(newName, newAngle) {
        if (this.hasMaxFavorites) {
            return false;
        }
        const newFavorite = {
            id: favorites.array.length + 1,
            name: newName,
            angle: newAngle
        };
        favorites.array.push(newFavorite);
        reapplyFavoriteSorting();
        umbrellaStore.sendFavorites();
        return true;
    }

    // Remove a favorite
    function remFavorite(index) {
        favorites.array.splice(index, 1); // 1. Remove Favorite
        reorderFavoritesIds(); // 2. Reorder IDs
        reapplyFavoriteSorting(); // 3. Reapply previous sorting
        umbrellaStore.sendFavorites(); // 4. Send changes to controller
    }

    // Remove all favorites
    function resetFavorites() {
        favorites.array = [];
        umbrellaStore.sendFavorites();
    }

    // Reset IDs to fill the gap that a removed favorite left behind
    // Works on copy of favorites first and replaces original array with result
    function reorderFavoritesIds() {
        let copy = JSON.parse(JSON.stringify(favorites.array));
        copy.sort((a, b) => {
            return a.id - b.id;
        });
        for (let i = 0; i < copy.length; i++) {
            copy[i].id = i + 1;
        }
        favorites.array = copy;
    }

    // Collection of favorites sorting functions
    const sortFavoritesBy = {
        id: function (save = true) {
            favorites.array.sort((a, b) => {
                return a.id - b.id;
            });
            favorites.sortedBy = save ? 'id' : favorites.sortedBy;
        },

        name: function (save = true) {
            favorites.array.sort((a, b) => {
                const nameA = a.name.toUpperCase();
                const nameB = b.name.toUpperCase();
                if (nameA < nameB) {
                    return -1;
                }
                if (nameA > nameB) {
                    return 1;
                }
                return 0;
            });
            favorites.sortedBy = save ? 'name' : favorites.sortedBy;
        },

        angle: function (save = true) {
            favorites.array.sort((a, b) => {
                return a.angle - b.angle;
            });
            favorites.sortedBy = save ? 'angle' : favorites.sortedBy;
        }
    };

    // Reapply previous favorites sorting
    function reapplyFavoriteSorting() {
        sortFavoritesBy[favorites.sortedBy](false);
    }

    // Lock
    // ----

    // Close lock
    function closeLock() {
        lock.by = lock.name;
        lock.isLocked = true;
        umbrellaStore.sendLock();
    }

    // Open lock
    function openLock() {
        lock.isLocked = false;
        lock.by = '';
        umbrellaStore.sendLock();
    }

    // Reset lock
    function resetLock() {
        lock.by = '';
        lock.isLocked = false;
        lock.name = '';
        umbrellaStore.sendLock();
    }

    // Screen
    // ------

    // Toggle on/off hardware screen
    function toggleScreen() {
        if (settings.hasScreen) {
            settings.useScreen = !settings.useScreen;
            umbrellaStore.sendScreen();
        } else {
            settings.useScreen = false;
        }
    }

    // Rotor settings
    // --------------

    // Toggle on/off speed control via PWM
    function togglePWM() {
        if (!isLockedByElse.value) {
            settings.usePWM = !settings.usePWM;
            umbrellaStore.sendRotorSettings();
        }
    }

    // Set PWM frequency
    function setPWMFreq(freq) {
        if (!isLockedByElse.value && isValidPWMFreq(freq)) {
            settings.pwmFreq = freq;
            umbrellaStore.sendPWMFreq();
        }
    }

    // Set reverse delay in ms
    function setReverseDelay(delay) {
        if (!isLockedByElse.value && isValidReverseDelay(delay)) {
            settings.reverseDelay = delay;
            umbrellaStore.sendReverseDelay();
        }
    }

    // Set I/O pins, state is updated when controller responds
    function setPins(newPins) {
        const names = Object.keys(allowedPins);
        if (!isLockedByElse.value && names.every((name) => isValidPin(newPins, name))) {
            umbrellaStore.sendPins(JSON.stringify(newPins, names));
        }
    }

    // Reset I/O pins to defaults
    function resetPins() {
        if (!isLockedByElse.value) {
            umbrellaStore.sendPins(JSON.stringify({ reset: true }));
        }
    }

    // *************
    return {
        allowedPins,
        pinNotes,
        pins,
        isValidPin,
        setPins,
        resetPins,
        pwmFreqMin,
        pwmFreqMax,
        reverseDelayMin,
        reverseDelayMax,
        getReverseDelayMsg,
        isValidReverseDelay,
        setReverseDelay,
        calibration,
        defaultFirmwareUrl,
        dividerFactor,
        getDividerMsg,
        favorites,
        settings,
        lock,
        firmware,
        hasMaxFavorites,
        isLockedByElse,
        getCalibrationMsg,
        getFavoritesMsg,
        getLockMsg,
        getScreenMsg,
        getRotorSettingsMsg,
        getPWMFreqMsg,
        isValidPWMFreq,
        getFirmwareKBytes,
        getOnTimeHumanized,
        isFirmwareValid,
        isValidFavoritesArray,
        addFavorite,
        remFavorite,
        resetFavorites,
        sortFavoritesBy,
        reapplyFavoriteSorting,
        closeLock,
        openLock,
        resetLock,
        toggleScreen,
        togglePWM,
        setPWMFreq
    };
});
