<template>
  <div class="flex-vst gap-one">
    <h2 class="medium hide-m flex-self-start">{{ $t('settings.users.menu') }}</h2>

    <!-- User list -->
    <SettingCard :title="$t('settings.users.title')">
      <template #icon>
        <Icon icon="fa-solid fa-users"></Icon>
      </template>

      <template #content>
        <p class="txt-dark">{{ $t('settings.users.dscr') }}</p>
        <ul class="txt-dark small roles">
          <li v-for="role in authStore.roles" :key="role">
            <b>{{ $t('settings.users.roles.' + role) }}</b>: {{ $t('settings.users.roleDscr.' + role) }}
          </li>
        </ul>

        <div class="users border-box">
          <template v-for="user in authStore.users.list" :key="user.name">
            <span class="bold wrd-break">
              <Icon icon="fa-solid fa-user"></Icon>&nbsp;{{ user.name }}
              <span v-if="user.name === authStore.auth.user" class="small txt-dark">
                ({{ $t('settings.users.you') }})
              </span>
            </span>
            <select
              :value="user.role"
              :aria-label="$t('settings.users.role')"
              @change="setRole(user, $event.target.value)"
            >
              <option v-for="role in authStore.roles" :key="role" :value="role">
                {{ $t('settings.users.roles.' + role) }}
              </option>
            </select>
            <input
              class="input-std-resp"
              type="password"
              autocomplete="new-password"
              maxlength="64"
              :placeholder="$t('settings.users.newPassword')"
              v-model="passwords[user.name]"
              @keyup.enter="setPassword(user)"
            />
            <div class="flex-cc gap-half">
              <button
                class="btn-std-resp"
                :title="$t('settings.users.setPasswordDscr')"
                :disabled="!isValidPassword(passwords[user.name])"
                @click="setPassword(user)"
              >
                <Icon icon="fa-solid fa-check"></Icon>
              </button>
              <button
                class="btn-std-resp"
                :title="$t('settings.users.deleteDscr')"
                @click="deleteUser(user)"
              >
                <Icon icon="fa-solid fa-trash"></Icon>
              </button>
            </div>
          </template>
        </div>

        <p v-if="authStore.users.error" class="bold">
          {{ $t('settings.users.errors.' + authStore.users.error) }}
        </p>
        <p class="small txt-dark">{{ $t('settings.users.reloginHint') }}</p>
      </template>
    </SettingCard>

    <!-- Add user -->
    <SettingCard :title="$t('settings.users.addTitle')">
      <template #icon>
        <Icon icon="fa-solid fa-plus"></Icon>
      </template>

      <template #content>
        <ShakeOnToggle class="add-user border-box" ref="form">
          <input
            class="input-std-resp"
            :class="{ 'red-outline': newName && !isValidName(newName) }"
            type="text"
            maxlength="32"
            autocomplete="off"
            autocapitalize="off"
            spellcheck="false"
            :placeholder="$t('settings.users.name')"
            v-model.trim="newName"
          />
          <input
            class="input-std-resp"
            :class="{ 'red-outline': newPassword && !isValidPassword(newPassword) }"
            type="password"
            autocomplete="new-password"
            maxlength="64"
            :placeholder="$t('settings.users.password')"
            v-model="newPassword"
            @keyup.enter="addUser"
          />
          <select v-model="newRole" :aria-label="$t('settings.users.role')">
            <option v-for="role in authStore.roles" :key="role" :value="role">
              {{ $t('settings.users.roles.' + role) }}
            </option>
          </select>
          <button
            class="btn-std-resp bold no-wrap-ellip"
            :disabled="isFull"
            @click="addUser"
          >
            <Icon icon="fa-solid fa-plus"></Icon>&nbsp;{{ $t('settings.users.add') }}
          </button>
        </ShakeOnToggle>
        <p class="small txt-dark">{{ $t('settings.users.rules', { max: maxUsers }) }}</p>
      </template>
    </SettingCard>
  </div>
</template>

<script setup>
import { ref, reactive, computed } from 'vue';
import SettingCard from '@/components/settings/SettingCard.vue';
import ShakeOnToggle from '@/components/ShakeOnToggle.vue';
import { useUmbrellaStore } from '@/stores/umbrella';
import { useAuthStore } from '@/stores/auth';
import { useI18n } from 'vue-i18n';

const { t } = useI18n();
const umbrellaStore = useUmbrellaStore();
const authStore = useAuthStore();

// Limits, see Users.h
const maxUsers = 8;

const passwords = reactive({});
const newName = ref('');
const newPassword = ref('');
const newRole = ref('view');
const form = ref(null);

const isFull = computed(() => authStore.users.list.length >= maxUsers);

function isValidName(name) {
  return /^[A-Za-z0-9._-]{1,32}$/.test(name || '');
}

function isValidPassword(password) {
  return !!password && password.length >= 4 && password.length <= 64;
}

function setRole(user, role) {
  umbrellaStore.sendUser('set', { name: user.name, role });
}

function setPassword(user) {
  const password = passwords[user.name];
  if (!isValidPassword(password)) {
    return;
  }
  umbrellaStore.sendUser('set', { name: user.name, password });
  passwords[user.name] = '';
}

function deleteUser(user) {
  if (confirm(t('settings.users.deleteAlert', { name: user.name }))) {
    umbrellaStore.sendUser('delete', { name: user.name });
  }
}

function addUser() {
  const exists = authStore.users.list.some((user) => user.name === newName.value);
  if (isFull.value || exists || !isValidName(newName.value) || !isValidPassword(newPassword.value)) {
    form.value.shake();
    return;
  }
  umbrellaStore.sendUser('set', { name: newName.value, password: newPassword.value, role: newRole.value });
  newName.value = '';
  newPassword.value = '';
  newRole.value = 'view';
}
</script>

<style lang="scss" scoped>
.roles {
  margin: 0;
  padding-left: 1.2em;
}

.users {
  display: grid;
  grid-template-columns: minmax(6em, 1fr) auto minmax(6em, 1fr) auto;
  align-items: center;
  gap: 0.5em 1em;

  @include small {
    grid-template-columns: 1fr auto;
  }
}

.add-user {
  display: grid;
  grid-template-columns: minmax(6em, 1fr) minmax(6em, 1fr) auto auto;
  align-items: center;
  gap: 0.5em 1em;

  @include small {
    grid-template-columns: 1fr;
  }
}

select {
  font: inherit;
  min-height: 2.3em;
  padding: 0.25em 0.6em;
  border: none;
  border-radius: 0.4em;
  color: var(--input-text-color);
  background-color: var(--input-color);
}
</style>
