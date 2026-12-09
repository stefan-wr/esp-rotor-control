<template>
  <SettingCard :title="$t('calibration.divider.title')">
    <template #icon>
      <Icon icon="fa-solid fa-microchip"></Icon>
    </template>

    <template #action>
      <span class="monospace no-wrap" :title="$t('calibration.divider.factor')"
        >&times;&nbsp;{{ settingsStore.dividerFactor.toFixed(4) }}</span
      >
    </template>

    <template #content>
      <p class="txt-dark">{{ $t('calibration.divider.dscr') }}</p>
      <p class="small txt-dark monospace">Rotor &mdash; R1 &mdash; ADC &mdash; R2 &mdash; GND</p>

      <ShakeOnToggle class="divider-inputs border-box" ref="dividerForm">
        <label for="divider-r1" class="small txt-dark">R1 in k&Omega;</label>
        <label for="divider-r2" class="small txt-dark">R2 in k&Omega;</label>
        <span></span>

        <input
          class="input-std-resp"
          :class="{ 'red-outline': !isR1Valid }"
          type="number"
          min="0"
          step="any"
          id="divider-r1"
          name="divider-r1"
          :placeholder="(settingsStore.calibration.r1 / 1000).toString()"
          v-model="newR1"
        />
        <input
          class="input-std-resp"
          :class="{ 'red-outline': !isR2Valid }"
          type="number"
          min="0"
          step="any"
          id="divider-r2"
          name="divider-r2"
          :placeholder="(settingsStore.calibration.r2 / 1000).toString()"
          v-model="newR2"
        />
        <button
          class="btn-std-resp bold no-wrap-ellip"
          :title="$t('calibration.divider.btnDscr')"
          :disabled="!isConfirmEnabled"
          @click="confirmDivider"
        >
          <Icon icon="fa-solid fa-check"></Icon>&nbsp;{{ $t('commons.accept') }}
        </button>
      </ShakeOnToggle>
    </template>
  </SettingCard>
</template>

<script setup>
import { ref, computed } from 'vue';
import SettingCard from '@/components/settings/SettingCard.vue';
import ShakeOnToggle from '@/components/ShakeOnToggle.vue';
import { useUmbrellaStore } from '@/stores/umbrella';
import { useSettingsStore } from '@/stores/settings';
const umbrellaStore = useUmbrellaStore();
const settingsStore = useSettingsStore();

// V-Models, values in kOhm, empty means "keep current value"
const newR1 = ref(null);
const newR2 = ref(null);

function isEmpty(value) {
  return value === null || value === '';
}

const isR1Valid = computed(() => isEmpty(newR1.value) || (typeof newR1.value === 'number' && newR1.value >= 0));
const isR2Valid = computed(() => isEmpty(newR2.value) || (typeof newR2.value === 'number' && newR2.value > 0));

const isConfirmEnabled = computed(() => {
  return isR1Valid.value && isR2Valid.value && !(isEmpty(newR1.value) && isEmpty(newR2.value));
});

const dividerForm = ref(null);

function confirmDivider() {
  if (!isConfirmEnabled.value) {
    dividerForm.value.shake();
    return;
  }
  const r1 = isEmpty(newR1.value) ? settingsStore.calibration.r1 : Math.round(newR1.value * 1000);
  const r2 = isEmpty(newR2.value) ? settingsStore.calibration.r2 : Math.round(newR2.value * 1000);
  umbrellaStore.sendDivider(r1, r2);
  newR1.value = null;
  newR2.value = null;
}
</script>

<style lang="scss" scoped>
.divider-inputs {
  display: grid;
  grid-template-columns: 1fr 1fr auto;
  align-items: center;
  column-gap: 1em;

  label {
    margin-bottom: 0.4em;
  }
}
</style>
