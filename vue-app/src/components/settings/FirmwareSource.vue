<template>
  <SettingCard :title="$t('settings.firmwareSource.title')">
    <template #icon>
      <Icon icon="fa-solid fa-download"></Icon>
    </template>

    <template #action>
      <button
        class="btn-std-resp bold"
        :title="$t('settings.firmwareSource.resetDscr')"
        :disabled="isDefault"
        @click="reset"
      >
        {{ $t('commons.reset') }}
      </button>
    </template>

    <template #content>
      <p class="txt-dark">{{ $t('settings.firmwareSource.dscr') }}</p>
      <p class="small txt-dark wrd-break monospace">{{ currentUrl }}</p>

      <ShakeOnToggle class="config-input border-box" ref="form">
        <input
          class="input-std-resp"
          :class="{ 'red-outline': !isValid }"
          type="url"
          maxlength="200"
          autocomplete="off"
          spellcheck="false"
          name="firmware-url"
          :placeholder="currentUrl"
          v-model.trim="newUrl"
          @keyup.enter="save"
        />
        <button
          class="btn-std-resp bold no-wrap-ellip"
          :title="$t('settings.firmwareSource.btnDscr')"
          :disabled="!isValid"
          @click="save"
        >
          <Icon icon="fa-solid fa-check"></Icon>&nbsp;{{ $t('commons.accept') }}
        </button>
      </ShakeOnToggle>

      <p class="small txt-dark" v-if="!isValid">{{ $t('settings.firmwareSource.invalid') }}</p>
      <p class="small txt-dark" v-else-if="!isDefault">{{ $t('settings.firmwareSource.hint') }}</p>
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

const newUrl = ref('');
const form = ref(null);

const currentUrl = computed(() => settingsStore.settings.firmwareUrl || settingsStore.defaultFirmwareUrl);
const isDefault = computed(() => currentUrl.value === settingsStore.defaultFirmwareUrl);

// Empty input restores the default on the device
const isValid = computed(() => {
  if (newUrl.value === '') {
    return true;
  }
  return newUrl.value.length <= 200 && /^https?:\/\/\S+$/i.test(newUrl.value);
});

function save() {
  if (!isValid.value) {
    form.value.shake();
    return;
  }
  umbrellaStore.sendConfig({ firmwareUrl: newUrl.value });
  newUrl.value = '';
}

function reset() {
  umbrellaStore.sendConfig({ firmwareUrl: '' });
  newUrl.value = '';
}
</script>

<style lang="scss" scoped>
.config-input {
  display: grid;
  grid-template-columns: 1fr auto;
  align-items: center;
  column-gap: 1em;
}
</style>
