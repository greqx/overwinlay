# Overwinlay widget SDK

The script at `https://overwinlay.local/overwinlay.js` creates `window.Overwinlay` in a widget page. Through it a page opens a link in the browser, hides the overlay, and opens the settings dialog. The file lives in `web/` and is served by the local virtual host, so no internet connection is needed to load the SDK.

## Setup

```html
<script src="https://overwinlay.local/overwinlay.js"></script>
<script>
  document.getElementById('open').addEventListener('click', function () {
    Overwinlay.openExternal('https://example.com').catch(function (err) {
      console.error(err.message);
    });
  });
</script>
```

The script defines `window.Overwinlay` synchronously while loading, so include it before your own code. If an object with that name already exists, the script exits without overwriting it. All methods return a `Promise` and only work inside a widget `iframe` at `https://widgets.overwinlay.local/<id>/index.html`; the parent page has no `window.Overwinlay`.

## Methods

### `Overwinlay.openExternal(url)`

Opens an absolute `http://` or `https://` URL in the default browser and hides the overlay. The string must be at most 2048 characters long.

```js
Overwinlay.openExternal('https://example.com')
  .then(function () { console.log('accepted'); })
  .catch(function (err) { console.error(err.message); });
```

The `Promise` resolves to `true` once the request has been accepted by the host page. Launching the browser and hiding the overlay happen in C++ after that; the SDK does not confirm that a browser tab actually opened.

It rejects with `Only http(s) URLs can be opened.` for relative URLs, `javascript:`, `file:`, `mailto:`, `data:`, and anything that does not parse as a URL. The argument is coerced to a string with `String(url)`.

### `Overwinlay.hide()`

Hides the overlay the same way `Esc` or a click on an empty part of the sheet does. Any open settings dialog or editor closes, and the widget's `Tab` capture is released. The `Promise` resolves to `true`.

```js
Overwinlay.hide().catch(function (err) { console.error(err.message); });
```

Show the overlay again with the global hotkey or from the tray icon. Calling the method when the overlay is already hidden or hiding is safe.

### `Overwinlay.openSettings()`

Opens the settings dialog (`Ctrl+,`). If the widget editor is open, it closes; the widget's `Tab` capture is reset. The `Promise` resolves to `true`. If the settings dialog is already open, the call does nothing.

```js
Overwinlay.openSettings().catch(function (err) { console.error(err.message); });
```

### `Overwinlay.version`

The number `1`, the API version.

## Errors

A rejection arrives as an `Error`; the text is in `err.message`:

| Message | Cause |
| --- | --- |
| `Overwinlay did not respond.` | The host did not reply within 4 seconds: the page is not ready yet, the request did not come from a widget, or the parent window is unreachable. |
| `Only http(s) URLs can be opened.` | The URL failed validation in `openExternal`. |
| `Unknown method: ...` | The bridge received a method that is not in the SDK. Public methods never trigger this. |
| `Request failed` | A reply arrived without error text. |

The 4-second timeout applies only to methods that return a `Promise`. Focus notifications (`tabFocus`) expect no reply.

## Focus and the `Tab` key

Normally `Tab` on the visible overlay opens and closes the "Widgets" panel. The exception is focus on a control inside a widget: in that case `Tab` and `Shift+Tab` move focus within the widget and do not open the panel.

An element owns `Tab` when it matches the selector

```text
input, textarea, select, button, a[href], summary, [tabindex], [contenteditable]
```

and also:

- is not `body` or `html`;
- is not `disabled`;
- has `tabIndex >= 0` (the last check is skipped for `contenteditable`).

A button with `tabindex="-1"` or a disabled field does not hold focus, so the next `Tab` opens the editor. When focus leaves the widget or the widget window loses focus, the mode turns off by itself. The host also resets it when the overlay hides, when the editor or settings dialog opens or closes. When focus sits on plain text or the widget background, `Tab` belongs to the app again.

Other global shortcuts keep working while focus is inside a widget: `Esc` hides the overlay, `Ctrl+,` opens settings, and the toggle hotkey hides or shows the overlay.

## Overlay behavior

- Clicks on a widget's buttons, fields, or other elements go to the widget. Clicking the widget's own background does nothing.
- Clicking an empty part of the sheet outside widgets, the panel, and the settings dialog hides the overlay.
- While the editor or settings dialog is open, widgets receive no mouse or keyboard input: the editor shield or the dialog sits on top.
- Plain `<a href="https://...">` links inside a widget do not open. Frame navigation is allowed only to `https://widgets.overwinlay.local/...` and `about:blank`; everything else is cancelled. Use `openExternal` to go to an external site.
- `window.open`, `target="_blank"`, and pop-up windows are blocked.
- `alert`, `confirm`, and `prompt` are disabled in the WebView2 settings. Build your own markup for messages and confirmations.
- The context menu, DevTools, and page zoom are disabled in the app window.

## What is available inside a widget

A widget is a regular web page: the DOM, CSS, Canvas, SVG, timers, `requestAnimationFrame`, `fetch`, `Intl`, and other browser APIs work. There is no access to the parent page's DOM, the filesystem, or processes.

All widgets share one origin, `https://widgets.overwinlay.local`, so `localStorage`, `IndexedDB`, and cookies are shared across the whole host. Prefix keys with the widget name to keep different widgets from colliding:

```js
localStorage.setItem('my-notes.text', textarea.value);
```

Storage lives in the WebView2 profile at `%LOCALAPPDATA%\Overwinlay\WebView2` and survives app restarts.

External scripts, fonts, and network requests follow normal browser rules, including CORS. Without internet access those resources will not load, so keeping assets in the widget folder is more reliable.

## Lifetime

A widget's `iframe` is created when the layout loads and lives for as long as the app runs. Hiding the overlay does not reload the page: state, timers, and subscriptions persist between shows. The **Refresh** button in the editor reloads the widget list and redraws the previews in the panel, but it does not reload widgets already on the sheet. A widget reloads on app restart, after it is removed from the sheet and added again, or when the overlay page itself reloads.

## How the bridge works

The SDK talks to the parent page through `postMessage`. A request looks like this:

```js
{ source: 'overwinlay-widget', id: 1, method: 'openExternal', params: { url: 'https://example.com' } }
```

The reply comes from `https://overwinlay.local` with `source: 'overwinlay-host'`:

```js
{ source: 'overwinlay-host', id: 1, ok: true, result: true }
// or
{ source: 'overwinlay-host', id: 1, ok: false, error: 'Only http(s) URLs can be opened.' }
```

A focus notification is sent without an `id` and expects no reply: `{ source: 'overwinlay-widget', method: 'tabFocus', params: { active: true } }`.

The host (`web/bridge.js`) accepts messages only from the origin `https://widgets.overwinlay.local`, and never from itself. The public `window.Overwinlay` methods are the supported interface; the raw message format may change and is not meant to be used directly from widgets.

## Common issues

| Symptom | What to check |
| --- | --- |
| `Overwinlay is not defined` | Is `<script src="https://overwinlay.local/overwinlay.js"></script>` included, and is `window.Overwinlay` not overwritten earlier? |
| `Overwinlay did not respond.` | The request did not come from a widget `iframe`, or the host page is still loading. |
| A link in the widget does not open | Regular frame navigation is cancelled. Call `Overwinlay.openExternal(url)`. |
| `Tab` opens "Widgets" instead of moving through fields | Focus is not on an element from the list above, the element is `disabled`, or it has `tabindex="-1"`. |
| Widget buttons do not respond | The editor or settings dialog is open, or the overlay is hidden. |
| `alert` or `confirm` does nothing | Script dialogs are disabled; use your own markup. |
