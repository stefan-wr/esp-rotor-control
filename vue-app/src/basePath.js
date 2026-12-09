// Base path handling
// ******************
// The app can be served directly by RotorControl ('/') or behind a reverse
// proxy under a sub-path (e.g. '/rotor/'). All requests are made relative to
// the page URL and routing uses the URL hash, so the app does not need to
// know the sub-path.
//
// This module must be imported before anything that builds URLs.

// Routes that used to be real paths before hash routing, e.g. '/settings/system'
const legacyRoute = /\/(settings(?:\/[a-z-]*)?|update)\/?$/;

function normalizeLocation() {
    const { pathname, search, hash } = window.location;
    let base = pathname;
    let route = '';

    // Convert old deep links to hash routes
    const match = !hash ? pathname.match(legacyRoute) : null;
    if (match) {
        base = pathname.slice(0, match.index + 1);
        route = '/' + match[1];
    }

    // Base must end with '/' so that relative URLs resolve below it
    if (!base.endsWith('/')) {
        base += '/';
    }

    if (base !== pathname || route) {
        window.history.replaceState(window.history.state, '', base + search + (route ? '#' + route : hash));
    }
}

normalizeLocation();

// => Absolute URL of a resource on RotorControl, relative to the app's base path
export function deviceUrl(path) {
    const url = new URL(path, window.location.href);
    url.hash = '';
    return url.href;
}

// => WebSocket URL on RotorControl, uses wss:// when the page is served via https://
export function deviceSocketUrl(path) {
    const url = new URL(deviceUrl(path));
    url.protocol = url.protocol === 'https:' ? 'wss:' : 'ws:';
    return url.href;
}
