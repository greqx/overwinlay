// Copyright (c) 2026 Greg
// SDK for widgets. Include it in a widget page with:
//   <script src="https://overwinlay.local/overwinlay.js"></script>
// It talks to the host page with postMessage; widgets cannot reach the host directly.
(function () {
  if (window.Overwinlay) return;

  var HOST_ORIGIN = 'https://overwinlay.local';
  var SOURCE = 'overwinlay-widget';
  var REQUEST_TIMEOUT = 4000;
  var pending = new Map();
  var nextId = 1;

  window.addEventListener('message', function (event) {
    if (event.origin !== HOST_ORIGIN) return;
    var msg = event.data;
    if (!msg || msg.source !== 'overwinlay-host') return;
    var entry = pending.get(msg.id);
    if (!entry) return;
    pending.delete(msg.id);
    clearTimeout(entry.timer);
    if (msg.ok) entry.resolve(msg.result);
    else entry.reject(new Error(msg.error || 'Request failed'));
  });

  function request(method, params) {
    return new Promise(function (resolve, reject) {
      var id = nextId++;
      var timer = setTimeout(function () {
        if (pending.delete(id)) reject(new Error('Overwinlay did not respond.'));
      }, REQUEST_TIMEOUT);
      pending.set(id, { resolve: resolve, reject: reject, timer: timer });
      window.parent.postMessage({ source: SOURCE, id: id, method: method, params: params || {} }, HOST_ORIGIN);
    });
  }

  function notify(method, params) {
    window.parent.postMessage({ source: SOURCE, method: method, params: params || {} }, HOST_ORIGIN);
  }

  // While keyboard focus sits on a widget control, Tab navigates inside the
  // widget instead of opening the arrangement panel.
  var tabFocus = false;
  var FOCUSABLE = 'input, textarea, select, button, a[href], summary, [tabindex], [contenteditable]';

  function ownsTab(el) {
    if (!el || el === document.body || el === document.documentElement) return false;
    if (typeof el.matches !== 'function') return false;
    if (el.disabled) return false;
    if (el.isContentEditable) return true;
    if (!el.matches(FOCUSABLE)) return false;
    return el.tabIndex >= 0;
  }

  function updateTabFocus() {
    var active = ownsTab(document.activeElement);
    if (active === tabFocus) return;
    tabFocus = active;
    notify('tabFocus', { active: active });
  }

  document.addEventListener('focusin', updateTabFocus);
  document.addEventListener('focusout', function () {
    // Let the browser move focus first, then re-check.
    setTimeout(updateTabFocus, 0);
  });
  // Losing focus to the host page (panel, settings) ends widget navigation.
  window.addEventListener('blur', function () {
    if (!tabFocus) return;
    tabFocus = false;
    notify('tabFocus', { active: false });
  });

  window.Overwinlay = {
    version: 1,
    // Opens an http(s) URL in the default browser and hides the overlay.
    openExternal: function (url) {
      return request('openExternal', { url: String(url) });
    },
    // Hides the overlay.
    hide: function () {
      return request('hide');
    },
    // Opens the settings dialog (Ctrl+,).
    openSettings: function () {
      return request('openSettings');
    },
  };
})();
