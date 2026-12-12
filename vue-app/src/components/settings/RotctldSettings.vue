<template>
  <SettingCard :title="$t('settings.rotctld.title')">
    <template #icon>
      <Icon icon="fa-solid fa-satellite-dish"></Icon>
    </template>

    <template #action>
      <span class="small bold no-wrap-ellip" :class="{ 'txt-dark': !s.rotctldClients }">
        {{ statusText }}
      </span>
    </template>

    <template #content>
      <p class="txt-dark">{{ $t('settings.rotctld.dscr') }}</p>

      <div class="rotctld-form border-box">
        <label for="rotctld-enabled">{{ $t('settings.rotctld.enabled') }}</label>
        <ToggleSwitch
          id="rotctld-enabled"
          :toggle="form.enabled"
          @toggle="form.enabled = !form.enabled"
        ></ToggleSwitch>

        <label for="rotctld-port">{{ $t('settings.rotctld.port') }}</label>
        <input
          id="rotctld-port"
          class="input-std-resp"
          :class="{ 'red-outline': !isPortValid }"
          type="number"
          min="1"
          max="65535"
          v-model.number="form.port"
        />

        <label for="rotctld-control">{{ $t('settings.rotctld.control') }}</label>
        <ToggleSwitch
          id="rotctld-control"
          :toggle="form.control"
          @toggle="form.control = !form.control"
        ></ToggleSwitch>

        <label for="rotctld-park">{{ $t('settings.rotctld.parkAz') }}</label>
        <input
          id="rotctld-park"
          class="input-std-resp"
          :class="{ 'red-outline': !isParkValid }"
          type="number"
          min="0"
          max="449"
          step="any"
          v-model.number="form.parkAz"
        />
      </div>

      <p class="small txt-dark" v-if="!isValid">{{ $t('settings.rotctld.invalid') }}</p>

      <ShakeOnToggle ref="shaker">
        <button
          class="btn-std-resp bold no-wrap-ellip"
          :title="$t('settings.rotctld.btnDscr')"
          :disabled="settingsStore.isLockedByElse || !isValid || !hasChanged"
          @click="save"
        >
          <Icon icon="fa-solid fa-check"></Icon>&nbsp;{{ $t('commons.accept') }}
        </button>
      </ShakeOnToggle>

      <details class="small txt-dark">
        <summary>{{ $t('settings.rotctld.usageTitle') }}</summary>
        <p class="monospace wrd-break">rotctl -m 2 -r {{ address }}</p>
        <p>{{ $t('settings.rotctld.usage') }}</p>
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
  port: 4533,
  control: true,
  parkAz: 0
});

function sync() {
  form.enabled = s.rotctldEnabled;
  form.port = s.rotctldPort;
  form.control = s.rotctldControl;
  form.parkAz = s.rotctldParkAz;
}

sync();
watch(() => [s.rotctldEnabled, s.rotctldPort, s.rotctldControl, s.rotctldParkAz], sync);

const address = computed(() => (s.hostname || 'rotor') + ':' + s.rotctldPort);

const statusText = computed(() => {
  if (!s.rotctldEnabled) {
    return t('settings.rotctld.statusOff');
  }
  if (!s.rotctldListening) {
    return t('settings.rotctld.statusNotListening');
  }
  return t('settings.rotctld.statusClients', { n: s.rotctldClients }, s.rotctldClients);
});

// Keep in sync with firmware (Rotctld.cpp)
const isPortValid = computed(
  () => Number.isInteger(form.port) && form.port >= 1 && form.port <= 65535
);
const isParkValid = computed(
  () => typeof form.parkAz === 'number' && form.parkAz >= 0 && form.parkAz <= 449
);
const isValid = computed(() => isPortValid.value && isParkValid.value);

const hasChanged = computed(
  () =>
    form.enabled !== s.rotctldEnabled ||
    form.port !== s.rotctldPort ||
    form.control !== s.rotctldControl ||
    form.parkAz !== s.rotctldParkAz
);

function save() {
  if (!isValid.value) {
    shaker.value.shake();
    return;
  }
  umbrellaStore.sendConfig({
    rotctldEnabled: form.enabled,
    rotctldPort: form.port,
    rotctldControl: form.control,
    rotctldParkAz: form.parkAz
  });
}
</script>

<style lang="scss" scoped>
.rotctld-form {
  display: grid;
  grid-template-columns: auto 1fr;
  align-items: center;
  gap: 0.5em 1em;
}

.rotctld-form > :nth-child(2n) {
  justify-self: stretch;
}

#rotctld-enabled,
#rotctld-control {
  justify-self: start;
}

summary {
  cursor: pointer;
}

details p {
  margin: 0.5em 0 0 0;
}
</style>
