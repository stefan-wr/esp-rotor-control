import { ref } from 'vue';
import { deviceSocketUrl } from '@/basePath';
import { defineStore } from 'pinia';

import { useRotorStore } from './rotor.js';
import { useSettingsStore } from './settings.js';
import { useUIStore } from './ui.js';
import { useAuthStore } from './auth.js';

/**
 * Main store handling all sockets sends and receives.
 * Distributes received messages down to all other stores.
 */
export const useUmbrellaStore = defineStore('umbrella', () => {
    // Other stores
    const rotorStore = useRotorStore();
    const settingsStore = useSettingsStore();
    const uiStore = useUIStore();
    const authStore = useAuthStore();

    // Check Connection
    // ****************
    const connectionTimeout = 5000;
    const hasLostConnection = ref(false);
    let timeOfLastMsg = new Date().getTime();

    function updateTimeOfLastMsg() {
        const date = new Date();
        timeOfLastMsg = date.getTime();
    }

    // Check for loss of connection by checking for incoming messages
    // Close socket if connection lost -> this will trigger initWebSocket
    function checkConnection() {
        const date = new Date();
        const now = date.getTime();
        if (now - timeOfLastMsg >= connectionTimeout) {
            hasLostConnection.value = true;
            console.log('Connection lost. Closing WebSocket.');
            if (socket.socket) {
                socket.socket.close();
            }
        }
    }

    // Start continuous connection test
    if (import.meta.env.PROD || true) {
        setInterval(checkConnection, connectionTimeout);
    }

    // Socket
    // ******
    const socket = {
        gateway: import.meta.env.DEV
            ? import.meta.env.VITE_SOCKET_GATEWAY
            : deviceSocketUrl('ws'),
        socket: null
    };

    if (import.meta.env.DEV) {
        console.log('Window.Location.Host: ', window.location.host);
        console.log('Socket Gateway: ', socket.gateway);
    }

    // Initialise Socket Events
    // ------------------------
    // The socket is authenticated with a single-use token from the
    // controller, which checks the browser's login.
    async function initWebSocket() {
        console.log('[' + socket.gateway + '] Open connection...');
        updateTimeOfLastMsg();
        let url = socket.gateway;
        try {
            const token = await authStore.fetchToken();
            url += (url.includes('?') ? '&' : '?') + 'token=' + encodeURIComponent(token);
        } catch (error) {
            console.warn('[' + socket.gateway + '] ' + error.message);
            if (import.meta.env.PROD) {
                setTimeout(initWebSocket, 2000);
                return;
            }
        }
        socket.socket = new WebSocket(url);
        // Open
        socket.socket.onopen = function (event) {
            console.log('[' + socket.gateway + '] Connected.');
        };
        // Close
        socket.socket.onclose = function (event) {
            console.log('[' + socket.gateway + '] Connection closed. (' + event.reason + ')');
            setTimeout(initWebSocket, 1000);
        };
        // Error
        socket.socket.onerror = function (event) {
            console.error('[' + socket.gateway + '] Error.');
            socket.socket.close();
        };
        // Receive message
        socket.socket.onmessage = receiveData;
    }

    // Socket main send function
    // -------------------------
    function sendData(data) {
        if (socket.socket && socket.socket.readyState === WebSocket.OPEN) {
            socket.socket.send(data);
        }
    }

    // Init socket
    // -----------
    initWebSocket();

    // ***************
    //    Receivers
    // ***************
    const identifiers = {
        rotor: 'ROTOR',
        settings: 'SETTINGS',
        ui: 'UI',
        calibration: 'CALIBRATION',
        favorites: 'FAVORITES',
        lock: 'LOCK',
        pins: 'PINS',
        auth: 'AUTH',
        users: 'USERS'
    };

    // Receivers collection
    const receivers = {
        [identifiers.rotor]: receiveRotorMsg,
        [identifiers.settings]: receiveSettingsMsg,
        [identifiers.ui]: () => {},
        [identifiers.calibration]: receiveCalibrationMsg,
        [identifiers.favorites]: receiveFavoritesMsg,
        [identifiers.lock]: receiveLockMsg,
        [identifiers.pins]: receivePinsMsg,
        [identifiers.auth]: receiveAuthMsg,
        [identifiers.users]: receiveUsersMsg
    };

    // Receive websocket message
    function receiveData(event) {
        hasLostConnection.value = false;
        updateTimeOfLastMsg();

        // Split msg-type-identifier from JSON data
        // Split at the first '|' only, message content may contain '|'
        const sepIdx = event.data.indexOf('|');
        const identifier = sepIdx < 0 ? event.data : event.data.slice(0, sepIdx);
        const msg = sepIdx < 0 ? '' : event.data.slice(sepIdx + 1);

        // Receive JSON message
        if (receivers.hasOwnProperty(identifier)) {
            receivers[identifier](msg);
            //console.log('[' + event.origin + '] ' + event.data);
        } else {
            console.warn(`ERROR: unknown message identifier '${identifier}'`);
        }
    }

    // Receiver for rotor message
    function receiveRotorMsg(msg) {
        let rotorMsg = JSON.parse(msg);
        for (let key in rotorMsg) {
            if (key in rotorStore.rotor) {
                rotorStore.rotor[key] = rotorMsg[key];
            } else {
                console.warn(`ERROR: key '${key}' not in rotor.`);
            }
        }
    }

    // Receiver for calibration message
    function receiveCalibrationMsg(msg) {
        let calibrationMsg = JSON.parse(msg);
        for (let key in calibrationMsg) {
            if (key in settingsStore.calibration) {
                settingsStore.calibration[key] = calibrationMsg[key];
            } else {
                console.warn(`ERROR: key '${key}' not in calibration.`);
            }
        }
    }

    // Receiver for favorites message
    function receiveFavoritesMsg(msg) {
        const parsedMsg = JSON.parse(msg);
        if (settingsStore.isValidFavoritesArray(parsedMsg)) {
            settingsStore.favorites.array = parsedMsg;
            settingsStore.reapplyFavoriteSorting();
        } else {
            // Received favorites are not valid -> reset them in UI and on controller
            console.error(`ERROR: received favorites are not valid: ${msg}`);
            settingsStore.favorites.array = [];
            sendFavorites('[]');
        }
    }

    // Receiver for settings message
    function receiveSettingsMsg(msg) {
        let settingsMsg = JSON.parse(msg);
        for (let key in settingsMsg) {
            if (key in settingsStore.settings) {
                settingsStore.settings[key] = settingsMsg[key];
            } else {
                console.warn(`ERROR: key '${key}' not in settings.`);
            }
        }
    }

    // Receiver for I/O pins message
    function receivePinsMsg(msg) {
        let pinsMsg = JSON.parse(msg);
        for (let key in pinsMsg) {
            if (key in settingsStore.pins) {
                settingsStore.pins[key] = pinsMsg[key];
            } else {
                console.warn(`ERROR: key '${key}' not in pins.`);
            }
        }
    }

    // Receiver for lock message
    function receiveLockMsg(msg) {
        let lockMsg = JSON.parse(msg);
        for (let key in lockMsg) {
            if (key in settingsStore.lock) {
                settingsStore.lock[key] = lockMsg[key];
            } else {
                console.warn(`ERROR: key '${key}' not in lock.`);
            }
        }
    }

    // Receiver for the logged in user and role
    function receiveAuthMsg(msg) {
        const authMsg = JSON.parse(msg);
        authStore.auth.user = authMsg.user;
        authStore.auth.role = authMsg.role;
    }

    // Receiver for the user list (admins only)
    function receiveUsersMsg(msg) {
        const usersMsg = JSON.parse(msg);
        if (Array.isArray(usersMsg.users)) {
            authStore.users.list = usersMsg.users;
        }
        authStore.users.error = usersMsg.error || '';
    }

    // *************
    //    Senders
    // *************

    // General message sender
    // ----------------------
    function sendMsg(identifier, msg) {
        sendData(`${identifier}|${msg}`);
    }

    // Specific senders
    // ----------------
    function sendRotation(dir) {
        sendMsg(identifiers.rotor, rotorStore.getRotationMsg(dir));
    }

    function sendSpeed() {
        sendMsg(identifiers.rotor, rotorStore.getSpeedMsg);
    }

    function sendTarget(angle) {
        sendMsg(identifiers.rotor, rotorStore.getTargetMessage(angle, uiStore.ui.useOverlap, uiStore.ui.useSmoothSpeed));
    }

    function sendCalibration(a1, u1, a2, u2) {
        sendMsg(identifiers.calibration, settingsStore.getCalibrationMsg(a1, u1, a2, u2));
    }

    function sendDivider(r1, r2) {
        sendMsg(identifiers.calibration, settingsStore.getDividerMsg(r1, r2));
    }

    function sendConfig(config) {
        sendMsg(identifiers.settings, JSON.stringify(config));
    }

    function sendFavorites() {
        sendMsg(identifiers.favorites, settingsStore.getFavoritesMsg);
    }

    function resetFavorites() {
        sendMsg(identifiers.favorites, '[]');
    }

    function sendLock() {
        sendMsg(identifiers.lock, settingsStore.getLockMsg);
    }

    function sendScreen() {
        sendMsg(identifiers.settings, settingsStore.getScreenMsg);
    }

    function sendRotorSettings() {
        sendMsg(identifiers.settings, settingsStore.getRotorSettingsMsg);
    }

    function sendPins(msg) {
        sendMsg(identifiers.pins, msg);
    }

    function sendPWMFreq() {
        sendMsg(identifiers.settings, settingsStore.getPWMFreqMsg);
    }

    function sendReverseDelay() {
        sendMsg(identifiers.settings, settingsStore.getReverseDelayMsg);
    }

    function sendUser(action, user) {
        authStore.users.error = '';
        sendMsg(identifiers.users, JSON.stringify({ action, ...user }));
    }

    // *************
    return {
        hasLostConnection,
        sendRotation,
        sendSpeed,
        sendTarget,
        sendCalibration,
        sendDivider,
        sendConfig,
        sendFavorites,
        resetFavorites,
        sendLock,
        sendScreen,
        sendRotorSettings,
        sendPWMFreq,
        sendReverseDelay,
        sendPins,
        sendUser
    };
});
