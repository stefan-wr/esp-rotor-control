<template>
  <SettingCard :title="$t('calibration.voltage.title')">
    <template #icon>
      <Icon icon="fa-solid fa-bolt"></Icon>
    </template>

    <template #content>
      <p class="txt-dark">
        {{ $t('calibration.voltage.dscr') }}
      </p>

      <div class="flex-cst gap-half voltages">
        <div class="border-box flex-csp gap-one flex-grow voltage-box" :title="$t('calibration.voltage.rotorDscr')">
          <span class="small txt-dark">{{ $t('calibration.voltage.rotor') }}</span>
          <span class="large monospace no-wrap">{{ rotorVolts.toFixed(3) }}&nbsp;V</span>
        </div>
        <div class="border-box flex-csp gap-one flex-grow voltage-box" :title="$t('calibration.voltage.adcDscr')">
          <span class="small txt-dark">{{ $t('calibration.voltage.adc') }}</span>
          <span class="large monospace no-wrap">{{ rotorStore.rotor.adc_v.toFixed(4) }}&nbsp;V</span>
        </div>
      </div>
    </template>
  </SettingCard>
</template>

<script setup>
import { computed } from 'vue';
import SettingCard from '@/components/settings/SettingCard.vue';
import { useRotorStore } from '@/stores/rotor';
import { useSettingsStore } from '@/stores/settings';
const rotorStore = useRotorStore();
const settingsStore = useSettingsStore();

const rotorVolts = computed(() => rotorStore.rotor.adc_v * settingsStore.dividerFactor);
</script>

<style lang="scss" scoped>
.voltages {
  flex-wrap: wrap;
}

.voltage-box {
  flex-basis: 48%;
  cursor: help;
}
</style>
