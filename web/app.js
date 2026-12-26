// Copyright (c) 2026 Greg
const bg = document.getElementById('bg');
const webview = window.chrome && window.chrome.webview;
const editor = createEditor(webview);
const settings = createSettings(webview);
const bridge = createBridge(webview, {
  onHide() {
    if (webview) webview.postMessage('close');
  },
  onOpenSettings() {
    if (!webview) return;
    bridge.resetTabFocus();
    editor.setActive(false);
    settings.setActive(true);
  },
});
let hideTimer = 0;

function showFrame(image) {
  clearTimeout(hideTimer);

  bg.classList.remove('ready');
  document.body.classList.remove('shown');
  bg.onload = () => {
    bg.classList.add('ready');
    document.body.classList.add('shown');
  };
  bg.src = image;
}

function hideSheet() {
  bridge.resetTabFocus();
  editor.setActive(false);
  settings.setActive(false);
  bg.classList.remove('ready');
  document.body.classList.remove('shown');
  clearTimeout(hideTimer);
  // A bit longer than the CSS opacity transition in style.css.
  hideTimer = setTimeout(() => webview && webview.postMessage('hidden'), 300);
}

function toggleEditor() {
  bridge.resetTabFocus();
  editor.toggle();
  if (editor.isActive()) settings.setActive(false);
}

function toggleSettings() {
  bridge.resetTabFocus();
  editor.setActive(false);
  settings.toggle();
}

if (webview) {
  webview.addEventListener('message', (event) => {
    const msg = event.data;
    if (typeof msg === 'string') {
      if (msg.startsWith('layout:')) {
        editor.setLayout(msg.slice(7));
      } else if (msg.startsWith('widgets:')) {
        let list = [];
        try {
          list = JSON.parse(msg.slice(8));
        } catch {
          list = [];
        }
        editor.setWidgets(list);
      } else if (msg.startsWith('settings:')) {
        settings.applySettings(msg.slice(9));
      }
      return;
    }
    if (!msg) return;
    if (msg.type === 'frame' && msg.image) showFrame(msg.image);
    else if (msg.type === 'hide') hideSheet();
    else if (msg.type === 'edit-toggle') toggleEditor();
    else if (msg.type === 'settings-toggle') toggleSettings();
    else if (msg.type === 'hotkey') settings.onHotkeyResult(msg);
    else if (msg.type === 'autostart') settings.onAutostartResult(msg);
  });

  webview.postMessage('ready');
}

// A click on the empty sheet (outside widgets and panels) puts the overlay away.
document.addEventListener('click', (event) => {
  if (event.button !== 0 || !webview) return;
  const body = document.body;
  if (!body.classList.contains('shown')) return;
  if (body.classList.contains('editing') || body.classList.contains('settings-open')) return;
  const target = event.target;
  if (target instanceof Element && target.closest('.widget, #panel, #settings-panel, #editor, #ghost')) return;
  webview.postMessage('close');
});

window.addEventListener('keydown', (event) => {
  if (event.key === 'Escape' && webview) {
    event.preventDefault();
    webview.postMessage('close');
  } else if (event.key === 'Tab' && !event.ctrlKey && !event.altKey && !event.metaKey && webview) {
    // Only reached when the global Tab hotkey could not be registered.
    if (bridge.isTabFocus()) return;
    event.preventDefault();
    toggleEditor();
  } else if (event.code === 'Comma' && event.ctrlKey && !event.altKey && !event.shiftKey && !event.metaKey && webview) {
    // Only reached when the global Ctrl+, hotkey could not be registered.
    event.preventDefault();
    toggleSettings();
  }
});
