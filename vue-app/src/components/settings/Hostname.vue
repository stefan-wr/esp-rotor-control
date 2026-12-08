<template>
  <SettingCard :title="$t('settings.hostname.title')">
    <template #icon>
      <Icon icon="fa-solid fa-wifi"></Icon>
    </template>

    <template #action>
      <span class="monospace wrd-break">{{ settingsStore.settings.hostname || '--' }}</span>
    </template>

    <template #content>
      <p class="txt-dark">
        {{ $t('settings.hostname.dscr', { example: exampleUrl }) }}
      </p>

      <ShakeOnToggle class="config-input border-box" ref="form">
        <input
          class="input-std-resp"
          :class="{ 'red-outline': !isValid }"
          type="text"
          maxlength="63"
          autocomplete="off"
          autocapitalize="off"
          spellcheck="false"
          name="hostname"
          :placeholder="settingsStore.settings.hostname"
          v-model.trim="newHostname"
          @keyup.enter="save"
        />
        <button
          class="btn-std-resp bold no-wrap-ellip"
          :title="$t('settings.hostname.btnDscr')"
          :disabled="!newHostname || !isValid"
          @click="save"
        >
          <Icon icon="fa-solid fa-check"></Icon>&nbsp;{{ $t('commons.accept') }}
        </button>
      </ShakeOnToggle>

      <p class="small txt-dark" v-if="!isValid">{{ $t('settings.hostname.invalid') }}</p>
      <p class="small" v-else-if="isPending">{{ $t('settings.hostname.pending') }}</p>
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

const newHostname = ref('');
const savedHostname = ref(null);
const form = ref(null);

const hostnameRegex = /^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$/;

const isValid = computed(() => {
  return newHostname.value === '' || hostnameRegex.test(newHostname.value.toLowerCase());
});

const exampleUrl = computed(() => (settingsStore.settings.hostname || 'rotor') + '.local');

// Show reboot hint once the device confirms the new hostname
const isPending = computed(() => {
  return savedHostname.value !== null && savedHostname.value === settingsStore.settings.hostname;
});

function save() {
  if (!newHostname.value || !isValid.value) {
    form.value.shake();
    return;
  }
  const name = newHostname.value.toLowerCase();
  savedHostname.value = name;
  umbrellaStore.sendConfig({ hostname: name });
  newHostname.value = '';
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
