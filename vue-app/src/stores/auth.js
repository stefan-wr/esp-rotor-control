import { computed, reactive } from 'vue';
import { defineStore } from 'pinia';
import { deviceUrl } from '@/basePath';

/**
 * Logged in user, role and the user list (admins only).
 * Roles: 'view' (sees the rotor state), 'rotate' (controls the rotor),
 * 'admin' (everything). The controller enforces the roles, the UI only
 * hides what a role can't use.
 */
export const useAuthStore = defineStore('auth', () => {
    const roles = ['view', 'rotate', 'admin'];

    const auth = reactive({
        user: '',
        role: ''
    });

    const users = reactive({
        list: [],
        error: ''
    });

    // Role not known yet: don't hide anything until the controller tells
    const isKnown = computed(() => auth.role !== '');
    const canRotate = computed(() => !isKnown.value || auth.role === 'rotate' || auth.role === 'admin');
    const isAdmin = computed(() => !isKnown.value || auth.role === 'admin');

    // => Has the user at least the given role? True while the role is unknown.
    function hasRole(role) {
        return !role || !isKnown.value || roles.indexOf(auth.role) >= roles.indexOf(role);
    }

    // => Get a single-use token for the WebSocket. The browser sends the
    // HTTP login (and asks for it, if needed).
    async function fetchToken() {
        const response = await fetch(deviceUrl('authenticate'), { cache: 'no-store' });
        if (!response.ok) {
            throw new Error(`Authentication failed (${response.status})`);
        }
        const data = await response.json();
        auth.user = data.user;
        auth.role = data.role;
        return data.token;
    }

    // => Log out: replace the browser's cached login with an invalid one,
    // then reload so the browser asks for a login again.
    function logout() {
        const xhr = new XMLHttpRequest();
        xhr.open('GET', deviceUrl('authenticate'), true, 'logout', 'logout');
        xhr.onloadend = () => window.location.reload();
        xhr.send();
    }

    return { roles, auth, users, isKnown, canRotate, isAdmin, hasRole, fetchToken, logout };
});
