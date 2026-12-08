<template>
  <SettingCard :title="$t('settings.pins.title')">
    <template #icon>
      <Icon icon="fa-solid fa-microchip"></Icon>
    </template>

    <template #action>
      <button
        class="btn-std-resp bold"
        :title="$t('settings.pins.resetDscr')"
        :disabled="settingsStore.isLockedByElse"
        @click="reset"
      >
        {{ $t('commons.reset') }}
      </button>
    </template>

    <template #content>
      <p class="txt-dark">{{ $t('settings.pins.dscr') }}</p>

      <div class="pins border-box">
        <template v-for="name in names" :key="name">
          <label :for="'pin-' + name">{{ $t('settings.pins.' + name) }}</label>
          <select
            v-model="newPins[name]"
            :id="'pin-' + name"
            :class="{ 'red-outline': !isValid(name) }"
            :disabled="settingsStore.isLockedByElse"
          >
            <option v-for="pin in settingsStore.allowedPins[name]" :key="pin" :value="pin">
              {{ pinLabel(pin) }}
            </option>
          </select>
        </template>
      </div>

      <p v-if="!allValid" class="bold">{{ $t('settings.pins.duplicate') }}</p>
      <p v-if="settingsStore.pins.rebootRequired" class="bold">
        {{ $t('settings.pins.rebootRequired') }}
      </p>

      <button
        class="btn-std-resp bold"
        :title="$t('settings.pins.btnDscr')"
        :disabled="settingsStore.isLockedByElse || !allValid || !hasChanged"
        @click="save"
      >
        <Icon icon="fa-solid fa-check"></Icon>&nbsp;{{ $t('commons.accept') }}
      </button>
    </template>
  </SettingCard>
</template>

<script setup>
import SettingCard from '@/components/settings/SettingCard.vue';
import { computed, reactive, watch } from 'vue';
import { useI18n } from 'vue-i18n';
import { useSettingsStore } from '@/stores/settings';

const { t } = useI18n();
const settingsStore = useSettingsStore();
const names = Object.keys(settingsStore.allowedPins);

// Edited pins, follow the pins stored on the controller
const newPins = reactive({});

function sync() {
  for (const name of names) {
    newPins[name] = settingsStore.pins[name];
  }
}

sync();
watch(() => names.map((name) => settingsStore.pins[name]), (now, before) => {
  if (now.some((pin, i) => pin !== before[i])) {
    sync();
  }
});

// Option text, with a note for pins with restrictions
function pinLabel(pin) {
  const note = settingsStore.pinNotes[pin];
  return note ? `GPIO ${pin} (${t('settings.pins.notes.' + note)})` : `GPIO ${pin}`;
}

// Pins are null until they were received from the controller
function isValid(name) {
  return newPins[name] === null || settingsStore.isValidPin(newPins, name);
}

const allValid = computed(() => names.every(isValid));
const hasChanged = computed(() =>
  names.some((name) => newPins[name] !== settingsStore.pins[name])
);

function save() {
  if (confirm(t('settings.pins.confirm'))) {
    settingsStore.setPins(newPins);
  }
}

function reset() {
  if (confirm(t('settings.pins.confirmReset'))) {
    settingsStore.resetPins();
    sync();
  }
}
</script>

<style lang="scss" scoped>
.pins {
  display: grid;
  grid-template-columns: 1fr auto;
  align-items: center;
  gap: 0.5em 1em;
}

select {
  font: inherit;
  min-height: 2.3em;
  min-width: 7em;
  padding: 0.25em 0.6em;
  border: none;
  border-radius: 0.4em;
  color: var(--input-text-color);
  background-color: var(--input-color);

  &:disabled {
    cursor: not-allowed;
    filter: brightness(80%);
  }
}
</style>
