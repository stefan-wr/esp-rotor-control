#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFi.h>
#include <mqtt_client.h>
#include <mutex>

#include <globals.h>
#include <Mqtt.h>
#include <Settings.h>
#include <Timer.h>
#include <RotorController.h>    // Exposes Global: rotor_ctrl
#include <RotorSocket.h>        // Exposes Global: websocket

#define MQTT_PREFS_KEY "mqttPrefs"
#define MQTT_MAX_HOST_LENGTH 64
#define MQTT_MAX_USER_LENGTH 64
#define MQTT_MAX_PASSWORD_LENGTH 64
#define MQTT_MAX_TOPIC_LENGTH 100
#define MQTT_MAX_PAYLOAD_LENGTH 160

namespace Mqtt {
    Config config;

    Preferences mqtt_prefs;
    esp_mqtt_client_handle_t client = nullptr;

    // Strings handed to the client, kept alive while it runs
    String base_topic;
    String client_id;
    String status_topic;

    // State shared between the MQTT task and the main loop
    volatile bool connected = false;
    volatile bool restart_pending = false;      // Config changed -> restart client in loop()
    volatile bool stop_pending = false;         // Connection lost during MQTT manual rotation
    volatile bool manual_rotation_by_mqtt = false;
    bool connected_prev = false;
    bool started = false;

    // Last published state
    struct {
        float angle = -1000.0f;
        int8_t rotation = 2;
        bool auto_rotating = false;
        float target = -1.0f;
        uint8_t speed = 255;
    } last;

    Timer publishCheck(250);        // Check for state changes, 4 Hz
    Timer heartbeat(30000);         // Publish state at least every 30 s

    // Forward declarations
    void stopClient();
    void startClient();

    // ******
    // Config
    // ******

    // => Load config from PREFS
    void loadConfig() {
        if (mqtt_prefs.begin(MQTT_PREFS_KEY, true)) {
            config.enabled = mqtt_prefs.getBool("enabled", false);
            config.host = mqtt_prefs.getString("host", "");
            config.port = mqtt_prefs.getUShort("port", 1883);
            config.user = mqtt_prefs.getString("user", "");
            config.password = mqtt_prefs.getString("password", "");
            config.topic = mqtt_prefs.getString("topic", "");
            mqtt_prefs.end();
        }
        Serial.print("[MQTT] ");
        if (config.enabled) {
            Serial.print("Broker: ");
            Serial.print(config.host);
            Serial.print(":");
            Serial.print(config.port);
            Serial.print(", base topic: ");
            Serial.println(getBaseTopic());
        } else {
            Serial.println("disabled.");
        }
    }

    // => Save config to PREFS
    bool saveConfig() {
        if (!mqtt_prefs.begin(MQTT_PREFS_KEY, false)) {
            Serial.println("[MQTT] Error: Could not open PREFS.");
            return false;
        }
        mqtt_prefs.putBool("enabled", config.enabled);
        mqtt_prefs.putString("host", config.host);
        mqtt_prefs.putUShort("port", config.port);
        mqtt_prefs.putString("user", config.user);
        mqtt_prefs.putString("password", config.password);
        mqtt_prefs.putString("topic", config.topic);
        mqtt_prefs.end();
        return true;
    }

    // => Check host name or IP address, no scheme or port
    bool isValidHost(const String &host) {
        if (host.isEmpty() || host.length() > MQTT_MAX_HOST_LENGTH) {
            return false;
        }
        for (size_t i = 0; i < host.length(); ++i) {
            const char c = host[i];
            if (!(isalnum(c) || c == '-' || c == '.' || c == '_' || c == ':')) {
                return false;
            }
        }
        return true;
    }

    // => Check base topic, no wildcards, not starting with '$'
    bool isValidTopic(const String &topic) {
        if (topic.length() > MQTT_MAX_TOPIC_LENGTH || topic.startsWith("$")) {
            return false;
        }
        for (size_t i = 0; i < topic.length(); ++i) {
            const char c = topic[i];
            if (c == '+' || c == '#' || c < 0x20) {
                return false;
            }
        }
        return true;
    }

    // => Apply new config, save it and restart client
    bool setConfig(bool enabled, const String &host, uint16_t port,
                   const String &user, const String *password, const String &topic) {
        String new_host = host;
        String new_user = user;
        String new_topic = topic;
        new_host.trim();
        new_user.trim();
        new_topic.trim();
        while (new_topic.endsWith("/")) {
            new_topic.remove(new_topic.length() - 1);
        }
        while (new_topic.startsWith("/")) {
            new_topic.remove(0, 1);
        }

        if ((enabled || !new_host.isEmpty()) && !isValidHost(new_host)) {
            Serial.println("[MQTT] Error: Invalid broker host.");
            return false;
        }
        if (port == 0) {
            Serial.println("[MQTT] Error: Invalid broker port.");
            return false;
        }
        if (new_user.length() > MQTT_MAX_USER_LENGTH ||
            (password != nullptr && password->length() > MQTT_MAX_PASSWORD_LENGTH)) {
            Serial.println("[MQTT] Error: User or password too long.");
            return false;
        }
        if (!isValidTopic(new_topic)) {
            Serial.println("[MQTT] Error: Invalid base topic.");
            return false;
        }

        config.enabled = enabled;
        config.host = new_host;
        config.port = port;
        config.user = new_user;
        if (password != nullptr) {
            config.password = *password;
        }
        config.topic = new_topic;
        restart_pending = true;
        return saveConfig();
    }

    // => Base topic in use
    String getBaseTopic() {
        if (!config.topic.isEmpty()) {
            return config.topic;
        }
        return "rotorcontrol/" + Settings::hostname;
    }

    // => Is the client connected to the broker?
    bool isConnected() {
        return connected;
    }

    // => Send MQTT settings and connection state to web clients, password is never sent
    void sendSettings() {
        String msg = MSG_ID_SETTINGS;
        msg += "|";

        StaticJsonDocument<512> doc;
        doc["mqttEnabled"] = config.enabled;
        doc["mqttHost"] = config.host;
        doc["mqttPort"] = config.port;
        doc["mqttUser"] = config.user;
        doc["mqttHasPassword"] = !config.password.isEmpty();
        doc["mqttTopic"] = config.topic;
        doc["mqttBaseTopic"] = getBaseTopic();
        doc["mqttConnected"] = (bool) connected;

        serializeJson(doc, msg);
        websocket.textAll(msg);
    }

    // **********
    // Publishing
    // **********

    // The MQTT task of ESP-IDF 4.4 sends only one queued (enqueued) message per
    // second, so queued state messages piled up during rotation and arrived far
    // too late. State is therefore published directly with esp_mqtt_client_publish()
    // from a small publisher task. It always sends the latest state only, older
    // states that weren't sent yet are dropped. This way a slow or stalled broker
    // connection can neither block the main loop nor build up a backlog.

    std::mutex client_mutex;            // Guards client against stopClient() while publishing
    std::mutex pending_mutex;           // Guards pending state
    String pending_state;
    String pending_angle;
    bool has_pending = false;
    TaskHandle_t publisher_task = nullptr;

    // => Publisher task, sends the latest pending state
    void publisherTask(void *param) {
        String state;
        String angle;
        String state_topic;
        String angle_topic;
        for (;;) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                if (!has_pending) {
                    continue;
                }
                state = pending_state;
                angle = pending_angle;
                has_pending = false;
            }
            std::lock_guard<std::mutex> lock(client_mutex);
            if (client == nullptr || !connected) {
                continue;
            }
            state_topic = base_topic + "/state";
            angle_topic = base_topic + "/angle";
            esp_mqtt_client_publish(client, state_topic.c_str(), state.c_str(), state.length(), 0, 1);
            esp_mqtt_client_publish(client, angle_topic.c_str(), angle.c_str(), angle.length(), 0, 1);
        }
    }

    // => Hand state over to the publisher task, replaces a state not sent yet
    void publishLatest(const String &state, const String &angle) {
        if (publisher_task == nullptr) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(pending_mutex);
            pending_state = state;
            pending_angle = angle;
            has_pending = true;
        }
        xTaskNotifyGive(publisher_task);
    }

    // => Current rotation as -1 (CCW), 0 (stopped), 1 (CW)
    int8_t getRotation() {
        if (!rotor_ctrl.is_rotating) {
            return 0;
        }
        return rotor_ctrl.direction ? 1 : -1;
    }

    // => Publish full rotor state
    void publishState() {
        const float angle = rotor_ctrl.rotor.last_angle;
        const int8_t rotation = getRotation();
        const bool auto_rotating = rotor_ctrl.is_auto_rotating;
        const float target = rotor_ctrl.auto_rotation_target;

        StaticJsonDocument<384> doc;
        doc["angle"] = round(angle * 10.0) / 10.0;
        doc["rotation"] = rotation;
        doc["direction"] = rotation == 0 ? "stop" : (rotation > 0 ? "cw" : "ccw");
        doc["autoRotating"] = auto_rotating;
        if (auto_rotating) {
            doc["target"] = round(target * 10.0) / 10.0;
        } else {
            doc["target"] = nullptr;
        }
        doc["speed"] = rotor_ctrl.max_speed;
        doc["currentSpeed"] = rotor_ctrl.current_speed;
        doc["angularSpeed"] = round(rotor_ctrl.angular_speed * 10.0) / 10.0;
        doc["adcVolts"] = round(rotor_ctrl.rotor.last_adc_volts * 10000.0) / 10000.0;
        doc["rotorVolts"] = round(rotor_ctrl.rotor.getRotorVolts() * 1000.0) / 1000.0;
        doc["adcOk"] = rotor_ctrl.rotor.getADCStatus();
        doc["screenOk"] = has_screen;
        doc["rssi"] = WiFi.RSSI();
        doc["uptime"] = millis() / 1000;
        doc["version"] = version;

        String payload;
        serializeJson(doc, payload);
        publishLatest(payload, String(angle, 1));

        last.angle = angle;
        last.rotation = rotation;
        last.auto_rotating = auto_rotating;
        last.target = target;
        last.speed = rotor_ctrl.max_speed;
        heartbeat.start();
    }

    // => Has the state changed enough to publish it?
    bool stateChanged() {
        return abs(rotor_ctrl.rotor.last_angle - last.angle) >= 0.5f ||
               getRotation() != last.rotation ||
               rotor_ctrl.is_auto_rotating != last.auto_rotating ||
               (rotor_ctrl.is_auto_rotating && rotor_ctrl.auto_rotation_target != last.target) ||
               rotor_ctrl.max_speed != last.speed;
    }

    // ********
    // Commands
    // ********

    // => Is a payload a number?
    bool isNumber(const String &s) {
        if (s.isEmpty()) {
            return false;
        }
        char *end;
        strtod(s.c_str(), &end);
        return *end == '\0';
    }

    // => Rotate to target angle, uses the UI defaults for overlap and smooth speed
    void commandTarget(float angle, bool use_overlap = true, bool use_smooth_speed = true) {
        if (isnan(angle) || angle < 0.0f || angle > 449.0f) {
            Serial.println("[MQTT] Error: Target out of range (0 to 449).");
            return;
        }
        manual_rotation_by_mqtt = false;
        rotor_ctrl.rotateTo(angle, use_overlap, use_smooth_speed);
    }

    // => Start / stop manual rotation: -1 CCW, 0 stop, 1 CW
    void commandRotation(int rotation) {
        switch (rotation) {
            case 0:
                manual_rotation_by_mqtt = false;
                rotor_ctrl.stop();
                break;
            case -1:
                rotor_ctrl.startRotation(0);
                manual_rotation_by_mqtt = rotor_ctrl.is_rotating;
                break;
            case 1:
                rotor_ctrl.startRotation(1);
                manual_rotation_by_mqtt = rotor_ctrl.is_rotating;
                break;
            default:
                Serial.println("[MQTT] Error: Invalid rotation.");
        }
    }

    // => Set max speed 0 to 100 %
    void commandSpeed(float speed) {
        if (isnan(speed)) {
            return;
        }
        rotor_ctrl.setMaxSpeed((uint8_t) constrain((int) speed, 0, 100));
    }

    // => JSON command, same keys as the web UI's ROTOR message
    void commandJson(const String &payload) {
        StaticJsonDocument<192> doc;
        DeserializationError err = deserializeJson(doc, payload);
        if (err) {
            Serial.print("[MQTT] Error: JSON parse failed: ");
            Serial.println(err.f_str());
            return;
        }

        JsonVariant val = doc["speed"];
        if (!val.isNull()) {
            commandSpeed(val.as<float>());
        }

        val = doc["rotation"];
        if (!val.isNull()) {
            commandRotation(val.as<int>());
        }

        val = doc["target"];
        if (!val.isNull()) {
            JsonVariant overlap = doc["useOverlap"];
            JsonVariant smooth = doc["useSmoothSpeed"];
            commandTarget(val.as<float>(),
                          overlap.isNull() ? true : overlap.as<bool>(),
                          smooth.isNull() ? true : smooth.as<bool>());
        }
    }

    // => Handle a received message
    void handleMessage(const String &topic, String payload) {
        payload.trim();
        if (verbose) {
            Serial.print("[MQTT] Received ");
            Serial.print(topic);
            Serial.print(": ");
            Serial.println(payload);
        }

        if (!topic.startsWith(base_topic + "/")) {
            return;
        }
        const String sub = topic.substring(base_topic.length() + 1);

        if (sub == "cmd") {
            commandJson(payload);

        } else if (sub == "set/target") {
            if (isNumber(payload)) {
                commandTarget(payload.toFloat());
            }

        } else if (sub == "set/speed") {
            if (isNumber(payload)) {
                commandSpeed(payload.toFloat());
            }

        } else if (sub == "set/rotate") {
            payload.toLowerCase();
            if (payload == "cw" || payload == "1" || payload == "right") {
                commandRotation(1);
            } else if (payload == "ccw" || payload == "-1" || payload == "left") {
                commandRotation(-1);
            } else if (payload == "stop" || payload == "0") {
                commandRotation(0);
            }

        } else if (sub == "set/stop") {
            commandRotation(0);
        }
    }

    // **********************
    // Client, runs in its own task
    // **********************

    // => MQTT event handler, called from the MQTT task
    void onMqttEvent(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
        esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t) event_data;

        switch ((esp_mqtt_event_id_t) event_id) {
            case MQTT_EVENT_CONNECTED: {
                Serial.println("[MQTT] Connected to broker.");
                esp_mqtt_client_publish(client, status_topic.c_str(), "online", 0, 1, 1);
                const String cmd_topic = base_topic + "/cmd";
                const String set_topic = base_topic + "/set/#";
                esp_mqtt_client_subscribe(client, cmd_topic.c_str(), 0);
                esp_mqtt_client_subscribe(client, set_topic.c_str(), 0);
                connected = true;
                break;
            }

            case MQTT_EVENT_DISCONNECTED:
                if (connected) {
                    Serial.println("[MQTT] Disconnected from broker.");
                }
                connected = false;
                // A manual rotation started via MQTT can't be stopped via MQTT anymore
                if (manual_rotation_by_mqtt) {
                    stop_pending = true;
                }
                break;

            case MQTT_EVENT_DATA:
                // Ignore messages that don't fit into a single event
                if (event->current_data_offset != 0 || event->data_len != event->total_data_len) {
                    break;
                }
                if (event->topic_len <= 0 || event->topic_len > MQTT_MAX_TOPIC_LENGTH + 16 ||
                    event->data_len > MQTT_MAX_PAYLOAD_LENGTH) {
                    break;
                }
                {
                    String topic;
                    topic.concat(event->topic, event->topic_len);
                    String payload;
                    payload.concat(event->data, event->data_len);
                    handleMessage(topic, payload);
                }
                break;

            case MQTT_EVENT_ERROR:
                if (verbose && event->error_handle != nullptr &&
                    event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
                    Serial.println("[MQTT] Error: Connection refused by broker (check user / password).");
                }
                break;

            default:
                break;
        }
    }

    // => Create and start the client with the current config
    void startClient() {
        std::lock_guard<std::mutex> lock(client_mutex);
        if (!config.enabled || config.host.isEmpty() || !in_station_mode) {
            return;
        }

        base_topic = getBaseTopic();
        status_topic = base_topic + "/status";
        client_id = Settings::hostname + "-" + esp_id;

        esp_mqtt_client_config_t cfg = {};
        cfg.host = config.host.c_str();
        cfg.port = config.port;
        cfg.transport = MQTT_TRANSPORT_OVER_TCP;
        cfg.client_id = client_id.c_str();
        if (!config.user.isEmpty()) {
            cfg.username = config.user.c_str();
            if (!config.password.isEmpty()) {
                cfg.password = config.password.c_str();
            }
        }
        cfg.lwt_topic = status_topic.c_str();
        cfg.lwt_msg = "offline";
        cfg.lwt_qos = 1;
        cfg.lwt_retain = 1;
        cfg.keepalive = 30;
        cfg.reconnect_timeout_ms = 10000;
        cfg.network_timeout_ms = 5000;
        cfg.task_prio = 2;

        client = esp_mqtt_client_init(&cfg);
        if (client == nullptr) {
            Serial.println("[MQTT] Error: Could not create client.");
            return;
        }
        esp_mqtt_client_register_event(client, (esp_mqtt_event_id_t) ESP_EVENT_ANY_ID, onMqttEvent, nullptr);
        if (esp_mqtt_client_start(client) != ESP_OK) {
            Serial.println("[MQTT] Error: Could not start client.");
            esp_mqtt_client_destroy(client);
            client = nullptr;
            return;
        }
        Serial.print("[MQTT] Connecting to ");
        Serial.print(config.host);
        Serial.print(":");
        Serial.println(config.port);
    }

    // => Stop and destroy the client, publishes "offline" first
    void stopClient() {
        std::lock_guard<std::mutex> lock(client_mutex);
        if (client == nullptr) {
            return;
        }
        if (connected) {
            esp_mqtt_client_publish(client, status_topic.c_str(), "offline", 0, 1, 1);
            esp_mqtt_client_disconnect(client);
        }
        esp_mqtt_client_stop(client);
        esp_mqtt_client_destroy(client);
        client = nullptr;
        connected = false;
        manual_rotation_by_mqtt = false;
    }

    // => Start the client if enabled, call once WiFi is connected
    void begin() {
        started = true;
        if (publisher_task == nullptr) {
            xTaskCreatePinnedToCore(publisherTask, "mqtt_pub", 4096, nullptr, 2,
                                    &publisher_task, tskNO_AFFINITY);
        }
        startClient();
    }

    // => Publish state when it changed, call from main loop
    void loop() {
        if (!started) {
            return;
        }

        // Config changed via web UI
        if (restart_pending) {
            restart_pending = false;
            stopClient();
            startClient();
            sendSettings();
        }

        // Stop a manual MQTT rotation if the broker connection was lost
        if (stop_pending) {
            stop_pending = false;
            if (manual_rotation_by_mqtt && rotor_ctrl.is_rotating && !rotor_ctrl.is_auto_rotating) {
                Serial.println("[MQTT] Connection lost during rotation, stopping rotor.");
                rotor_ctrl.stop();
            }
            manual_rotation_by_mqtt = false;
        }

        // Manual rotation was stopped by someone else
        if (manual_rotation_by_mqtt && !rotor_ctrl.is_rotating) {
            manual_rotation_by_mqtt = false;
        }

        // Connection state changed -> tell web clients, publish full state
        const bool is_connected = connected;
        if (is_connected != connected_prev) {
            connected_prev = is_connected;
            sendSettings();
            if (is_connected) {
                publishState();
            }
        }

        if (is_connected && publishCheck.passed()) {
            if (stateChanged() || heartbeat.passed(false)) {
                publishState();
            }
        }
    }
}
