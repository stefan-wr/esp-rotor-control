<template>
  <SettingCard :title="$t('settings.mqtt.title')">
    <template #icon>
      <Icon icon="fa-solid fa-tower-broadcast"></Icon>
    </template>

    <template #action>
      <span class="small bold no-wrap-ellip" :class="{ 'txt-dark': !s.mqttConnected }">
        {{ statusText }}
      </span>
    </template>

    <template #content>
      <p class="txt-dark">{{ $t('settings.mqtt.dscr', { example: defaultTopic }) }}</p>

      <div class="mqtt-form border-box">
        <label for="mqtt-enabled">{{ $t('settings.mqtt.enabled') }}</label>
        <ToggleSwitch
          id="mqtt-enabled"
          :toggle="form.enabled"
          @toggle="form.enabled = !form.enabled"
        ></ToggleSwitch>

        <label for="mqtt-host">{{ $t('settings.mqtt.host') }}</label>
        <input
          id="mqtt-host"
          class="input-std-resp"
          :class="{ 'red-outline': !isHostValid }"
          type="text"
          maxlength="64"
          autocomplete="off"
          autocapitalize="off"
          spellcheck="false"
          placeholder="broker.local"
          v-model.trim="form.host"
        />

        <label for="mqtt-port">{{ $t('settings.mqtt.port') }}</label>
        <input
          id="mqtt-port"
          class="input-std-resp"
          :class="{ 'red-outline': !isPortValid }"
          type="number"
          min="1"
          max="65535"
          v-model.number="form.port"
        />

        <label for="mqtt-user">{{ $t('settings.mqtt.user') }}</label>
        <input
          id="mqtt-user"
          class="input-std-resp"
          type="text"
          maxlength="64"
          autocomplete="off"
          autocapitalize="off"
          spellcheck="false"
          :placeholder="$t('settings.mqtt.optional')"
          v-model.trim="form.user"
        />

        <label for="mqtt-password">{{ $t('settings.mqtt.password') }}</label>
        <input
          id="mqtt-password"
          class="input-std-resp"
          type="password"
          maxlength="64"
          autocomplete="new-password"
          :disabled="form.clearPassword"
          :placeholder="s.mqttHasPassword ? $t('settings.mqtt.passwordSet') : $t('settings.mqtt.optional')"
          v-model="form.password"
        />

        <template v-if="s.mqttHasPassword">
          <label for="mqtt-clear-password">{{ $t('settings.mqtt.clearPassword') }}</label>
          <input id="mqtt-clear-password" type="checkbox" v-model="form.clearPassword" />
        </template>

        <label for="mqtt-topic">{{ $t('settings.mqtt.topic') }}</label>
        <input
          id="mqtt-topic"
          class="input-std-resp"
          :class="{ 'red-outline': !isTopicValid }"
          type="text"
          maxlength="100"
          autocomplete="off"
          autocapitalize="off"
          spellcheck="false"
          :placeholder="defaultTopic"
          v-model.trim="form.topic"
        />
      </div>

      <p class="small txt-dark" v-if="!isValid">{{ $t('settings.mqtt.invalid') }}</p>

      <ShakeOnToggle ref="shaker">
        <button
          class="btn-std-resp bold no-wrap-ellip"
          :title="$t('settings.mqtt.btnDscr')"
          :disabled="settingsStore.isLockedByElse || !isValid || !hasChanged"
          @click="save"
        >
          <Icon icon="fa-solid fa-check"></Icon>&nbsp;{{ $t('commons.accept') }}
        </button>
      </ShakeOnToggle>

      <details class="small txt-dark">
        <summary>{{ $t('settings.mqtt.topicsTitle') }}</summary>
        <ul class="topics monospace wrd-break">
          <li v-for="item in topics" :key="item.topic">
            <span class="bold">{{ baseTopic }}/{{ item.topic }}</span>: {{ $t('settings.mqtt.topics.' + item.key) }}
            <template v-if="item.key === 'cmd'">{{ cmdExamples }}</template>
          </li>
        </ul>
      </details>
    </template>
  </SettingCard>
</template>

<script setup>
import { computed, reactive, ref, watch } from 'vue';
import { useI18n } from 'vue-i18n';
import SettingCard from '@/components/settings/SettingCard.vue';
import ShakeOnToggle from '@/components/ShakeOnToggle.vue';
import ToggleSwitch from '@/components/ToggleSwitch.vue';
import { useUmbrellaStore } from '@/stores/umbrella';
import { useSettingsStore } from '@/stores/settings';

const { t } = useI18n();
const umbrellaStore = useUmbrellaStore();
const settingsStore = useSettingsStore();
const s = settingsStore.settings;
const shaker = ref(null);

// Edited values, follow the values stored on the controller
const form = reactive({
  enabled: false,
  host: '',
  port: 1883,
  user: '',
  password: '',
  clearPassword: false,
  topic: ''
});

function sync() {
  form.enabled = s.mqttEnabled;
  form.host = s.mqttHost;
  form.port = s.mqttPort;
  form.user = s.mqttUser;
  form.password = '';
  form.clearPassword = false;
  form.topic = s.mqttTopic;
}

sync();
watch(
  () => [s.mqttEnabled, s.mqttHost, s.mqttPort, s.mqttUser, s.mqttHasPassword, s.mqttTopic],
  sync
);

const topics = [
  { topic: 'state', key: 'state' },
  { topic: 'angle', key: 'angle' },
  { topic: 'status', key: 'status' },
  { topic: 'cmd', key: 'cmd' },
  { topic: 'set/target', key: 'target' },
  { topic: 'set/rotate', key: 'rotate' },
  { topic: 'set/speed', key: 'speed' },
  { topic: 'set/stop', key: 'stop' }
];

const cmdExamples =
  '{"target": 180}, {"rotation": 1}, {"rotation": 0}, {"speed": 60}';

const defaultTopic = computed(() => 'rotorcontrol/' + (s.hostname || 'rotor'));
const baseTopic = computed(() => {
  const topic = form.topic.replace(/^\/+|\/+$/g, '');
  return topic || defaultTopic.value;
});

const statusText = computed(() => {
  if (!s.mqttEnabled) {
    return t('settings.mqtt.statusOff');
  }
  return s.mqttConnected ? t('settings.mqtt.statusConnected') : t('settings.mqtt.statusDisconnected');
});

// Keep in sync with firmware (Mqtt.cpp)
const isHostValid = computed(() => {
  if (form.host === '') {
    return !form.enabled;
  }
  return form.host.length <= 64 && /^[A-Za-z0-9._:-]+$/.test(form.host);
});
const isPortValid = computed(
  () => Number.isInteger(form.port) && form.port >= 1 && form.port <= 65535
);
const isTopicValid = computed(
  () => form.topic.length <= 100 && !/[+#]/.test(form.topic) && !form.topic.startsWith('$')
);
const isValid = computed(() => isHostValid.value && isPortValid.value && isTopicValid.value);

const hasChanged = computed(
  () =>
    form.enabled !== s.mqttEnabled ||
    form.host !== s.mqttHost ||
    form.port !== s.mqttPort ||
    form.user !== s.mqttUser ||
    form.password !== '' ||
    form.clearPassword ||
    form.topic !== s.mqttTopic
);

function save() {
  if (!isValid.value) {
    shaker.value.shake();
    return;
  }
  const config = {
    mqttEnabled: form.enabled,
    mqttHost: form.host,
    mqttPort: form.port,
    mqttUser: form.user,
    mqttTopic: form.topic
  };
  // Password is only sent when changed, an empty string removes it
  if (form.clearPassword) {
    config.mqttPassword = '';
  } else if (form.password !== '') {
    config.mqttPassword = form.password;
  }
  umbrellaStore.sendConfig(config);
  form.password = '';
  form.clearPassword = false;
}
</script>

<style lang="scss" scoped>
.mqtt-form {
  display: grid;
  grid-template-columns: auto 1fr;
  align-items: center;
  gap: 0.5em 1em;
}

.mqtt-form > :nth-child(2n) {
  justify-self: stretch;
}

#mqtt-enabled,
#mqtt-clear-password {
  justify-self: start;
}

.topics {
  margin: 0.5em 0 0 0;
  padding-left: 1.2em;
  display: flex;
  flex-direction: column;
  gap: 0.25em;
}

summary {
  cursor: pointer;
}
</style>
