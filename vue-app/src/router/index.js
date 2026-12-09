import { createRouter, createWebHashHistory } from 'vue-router';
import MainView from '../views/MainView.vue';
import SettingsView from '../views/SettingsView.vue';
//import SettingsViewOld from '../views/SettingsViewOld.vue';
import MessageView from '../views/MessageView.vue';
import UpdateView from '../views/UpdateView.vue';
import SettingsSystem from '../components/settings/SettingsSystem.vue';
import SettingsUI from '../components/settings/SettingsUI.vue';
import SettingsFeatures from '../components/settings/SettingsFeatures.vue';
import SettingsCalibration from '../components/settings/SettingsCalibration.vue';
import SettingsLicenses from '../components/settings/SettingsLicenses.vue';
import SettingsUsers from '../components/settings/SettingsUsers.vue';
import { useAuthStore } from '@/stores/auth';

const router = createRouter({
    // Hash history: works directly and behind a reverse proxy under any sub-path
    history: createWebHashHistory(),
    routes: [
        // Root Page
        // ---------
        {
            path: '/',
            name: 'main',
            component: MainView
        },

        // Settings Page
        // -------------
        // {
        //     path: '/settings-old',
        //     name: 'settings-old',
        //     component: SettingsViewOld
        // },
        {
            path: '/settings',
            component: SettingsView,
            children: [
                { path: '', redirect: {name: 'system'} },
                // meta.role: minimum user role, the controller enforces it too
                { path: 'system', name: 'system', component: SettingsSystem, meta: { role: 'admin' } },
                { path: 'ui', name: 'ui', component: SettingsUI },
                { path: 'features', name: 'features', component: SettingsFeatures, meta: { role: 'rotate' } },
                { path: 'calibration', name : 'calibration', component: SettingsCalibration, meta: { role: 'admin' } },
                { path: 'users', name: 'users', component: SettingsUsers, meta: { role: 'admin' } },
                { path: 'licenses', name: 'licenses', component: SettingsLicenses }
            ]
        },

        // Message Views
        // -------------
        {
            path: '/settings',
            name: 'reboot',
            component: MessageView,
            props: {
                message: 'messages.reboot',
                pushTo: 'system',
                pushAfter: 5000,
                disableHeaderLinks: true
            }
        },
        {
            path: '/settings',
            name: 'reboot-failed',
            component: MessageView,
            props: {
                message: 'messages.rebootFailed',
                pushTo: 'system',
                pushAfter: 5000
            }
        },
        {
            path: '/settings',
            name: 'disconnect',
            component: MessageView,
            props: {
                message: 'messages.disconnect',
                disableHeaderLinks: true
            }
        },
        {
            path: '/settings',
            name: 'disconnect-failed',
            component: MessageView,
            props: {
                message: 'messages.disconnectFailed',
                pushTo: 'system',
                pushAfter: 5000
            }
        },
        {
            path: '/update',
            name: 'update',
            component: UpdateView,
            meta: { role: 'admin' }
        },

        // Catch-all route to main page
        {
            path: '/:pathMatch(.*)',
            component: MainView
        }
    ]
});

// Send users to the interface settings if their role doesn't allow a page
export function allowedRoute(to) {
    const authStore = useAuthStore();
    if (to.matched.every((record) => authStore.hasRole(record.meta.role))) {
        return true;
    }
    return { name: 'ui' };
}

router.beforeEach(allowedRoute);

export default router;
