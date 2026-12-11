<template>
  <SettingCard :title="$t('settings.hardware.title')">
    <template #icon>
      <Icon icon="fa-solid fa-microchip"></Icon>
    </template>

    <template #action>
      <span class="status bold" :class="{ alert: hasProblem }">
        <Icon :icon="hasProblem ? 'fa-solid fa-circle-exclamation' : 'fa-solid fa-circle-check'"></Icon>
        &nbsp;{{ hasProblem ? $t('settings.hardware.problem') : $t('settings.hardware.allOk') }}
      </span>
    </template>

    <template #content>
      <p class="txt-dark">{{ $t('settings.hardware.dscr') }}</p>

      <div class="border-box flex-vst gap-one">
        <div class="flex-csp gap-one" v-for="item in items" :key="item.key">
          <span class="txt-dark">{{ $t('settings.hardware.' + item.key) }}</span>
          <span class="status no-wrap-ellip" :class="{ alert: item.state === 'notDetected' }">
            <Icon :icon="stateIcon(item.state)"></Icon>
            &nbsp;{{ $t('settings.hardware.' + item.state) }}
          </span>
        </div>
      </div>

      <p class="bold" v-if="settingsStore.settings.adcOk === false">
        {{ $t('settings.hardware.adcMissing') }}
      </p>
      <p class="small txt-dark" v-if="hasProblem && settingsStore.pins.sda !== null">
        {{ $t('settings.hardware.checkBus', { sda: settingsStore.pins.sda, scl: settingsStore.pins.scl }) }}
      </p>
    </template>
  </SettingCard>
</template>

<script setup>
import SettingCard from '@/components/settings/SettingCard.vue';
import { computed } from 'vue';
import { useSettingsStore } from '@/stores/settings';

const settingsStore = useSettingsStore();

// Display: probed on the I2C bus at boot (hasScreen), may be switched off (useScreen)
const displayState = computed(() => {
  if (settingsStore.settings.version === '--') {
    return 'unknown';
  }
  if (!settingsStore.settings.hasScreen) {
    return 'notDetected';
  }
  return settingsStore.settings.useScreen ? 'detected' : 'detectedOff';
});

// ADC: result of the ADS1115 initialisation at boot
const adcState = computed(() => {
  if (settingsStore.settings.adcOk === null) {
    return 'unknown';
  }
  return settingsStore.settings.adcOk ? 'detected' : 'notDetected';
});

const items = computed(() => [
  { key: 'display', state: displayState.value },
  { key: 'adc', state: adcState.value }
]);

const hasProblem = computed(() => items.value.some((item) => item.state === 'notDetected'));

function stateIcon(state) {
  switch (state) {
    case 'notDetected':
      return 'fa-solid fa-circle-exclamation';
    case 'unknown':
      return 'fa-solid fa-circle-question';
    default:
      return 'fa-solid fa-circle-check';
  }
}
</script>

<style lang="scss" scoped>
.status {
  font-variant-numeric: tabular-nums;
}

.alert {
  color: var(--alert-color);
}
</style>
