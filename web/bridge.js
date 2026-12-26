// Copyright (c) 2026 Greg
// Host side of the widget bridge: widgets talk to it through window.postMessage
// (their SDK is served at https://overwinlay.local/overwinlay.js).
function createBridge(webview, handlers) {
  const HOST_ORIGIN = 'https://overwinlay.local';
  const WIDGET_ORIGIN = 'https://widgets.overwinlay.local';
  const SOURCE = 'overwinlay-widget';
  let tabFocus = false;

  function setTabFocus(active) {
    active = !!active;
    if (tabFocus === active) return;
    tabFocus = active;
    if (webview) webview.postMessage('widget-tab:' + (active ? '1' : '0'));
  }

  function isExternalHttpUrl(value) {
    if (typeof value !== 'string' || value.length > 2048) return false;
    try {
      const url = new URL(value);
      return url.protocol === 'http:' || url.protocol === 'https:';
    } catch {
      return false;
    }
  }

  function reply(source, origin, id, ok, payload) {
    const message = { source: 'overwinlay-host', id, ok };
    if (ok) message.result = payload;
    else message.error = payload || 'Request failed';
    source.postMessage(message, origin);
  }

  // Returns nothing: unknown methods still get an error reply, fire-and-forget
  // messages without an id (like tabFocus) are handled silently.
  function dispatch(method, params) {
    params = params || {};
    switch (method) {
      case 'openExternal': {
        const url = params.url;
        if (!isExternalHttpUrl(url)) return { ok: false, error: 'Only http(s) URLs can be opened.' };
        if (webview) webview.postMessage('open-url:' + url);
        return { ok: true, result: true };
      }
      case 'hide': {
        if (handlers.onHide) handlers.onHide();
        return { ok: true, result: true };
      }
      case 'openSettings': {
        if (handlers.onOpenSettings) handlers.onOpenSettings();
        return { ok: true, result: true };
      }
      default:
        return { ok: false, error: 'Unknown method: ' + String(method) };
    }
  }

  window.addEventListener('message', (event) => {
    // Only our own widget iframes may use the bridge.
    if (event.origin !== WIDGET_ORIGIN) return;
    if (event.source === window) return;
    const msg = event.data;
    if (!msg || typeof msg !== 'object' || msg.source !== SOURCE) return;

    if (msg.method === 'tabFocus') {
      setTabFocus(!!(msg.params && msg.params.active));
      return;
    }

    const hasId = typeof msg.id === 'number';
    const result = dispatch(msg.method, msg.params);
    if (!hasId) return;
    if (result.ok) reply(event.source, event.origin, msg.id, true, result.result);
    else reply(event.source, event.origin, msg.id, false, result.error);
  });

  return {
    setTabFocus,
    resetTabFocus() {
      setTabFocus(false);
    },
    isTabFocus() {
      return tabFocus;
    },
  };
}
