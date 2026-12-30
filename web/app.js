// Copyright (c) 2026 Greg
const bg = document.getElementById('bg');
// window.chrome.webview есть только внутри WebView2; в обычном браузере страница хотя бы не должна падать.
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
  // Кадр мог прийти, пока идёт затухание: отменяем отправку hidden.
  clearTimeout(hideTimer);

  // Снимаем классы до подмены src, чтобы onload снова запустил плавное появление.
  bg.classList.remove('ready');
  document.body.classList.remove('shown');
  bg.onload = () => {
    bg.classList.add('ready');
    document.body.classList.add('shown');
  };
  bg.src = image;
}

function hideSheet() {
  // Сбрасываем захват Tab и закрываем панели до анимации, чтобы после скрытия не осталось активных элементов.
  bridge.resetTabFocus();
  editor.setActive(false);
  settings.setActive(false);
  bg.classList.remove('ready');
  document.body.classList.remove('shown');
  clearTimeout(hideTimer);
  // Чуть больше времени, чем длится переход прозрачности в style.css.
  hideTimer = setTimeout(() => webview && webview.postMessage('hidden'), 300);
}

function toggleEditor() {
  // Открытие редактора закрывает настройки: два окна одновременно не показываем.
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
    // Строки несут длинные JSON-данные (layout, widgets, settings). Объекты несут короткие команды и ответы хоста.
    if (typeof msg === 'string') {
      if (msg.startsWith('layout:')) {
        editor.setLayout(msg.slice(7));
      } else if (msg.startsWith('widgets:')) {
        // Битый JSON от хоста не должен ронять страницу: показываем пустой список виджетов.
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
    // Команды хоста: новый кадр, затухание, переключение панелей и ответы на запросы настроек.
    if (msg.type === 'frame' && msg.image) showFrame(msg.image);
    else if (msg.type === 'hide') hideSheet();
    else if (msg.type === 'edit-toggle') toggleEditor();
    else if (msg.type === 'settings-toggle') toggleSettings();
    else if (msg.type === 'hotkey') settings.onHotkeyResult(msg);
    else if (msg.type === 'autostart') settings.onAutostartResult(msg);
  });

  // Сообщаем хосту, что обработчики готовы: только после этого он пришлёт данные и сможет показать окно.
  webview.postMessage('ready');
}

// Клик по пустому месту листа (вне виджетов и панелей) скрывает оверлей.
document.addEventListener('click', (event) => {
  if (event.button !== 0 || !webview) return;
  const body = document.body;
  if (!body.classList.contains('shown')) return;
  if (body.classList.contains('editing') || body.classList.contains('settings-open')) return;
  // target может быть вложенным элементом, поэтому проверяем ближайший контейнер, а не сам target.
  const target = event.target;
  if (target instanceof Element && target.closest('.widget, #panel, #settings-panel, #editor, #ghost')) return;
  webview.postMessage('close');
});

window.addEventListener('keydown', (event) => {
  if (event.key === 'Escape' && webview) {
    event.preventDefault();
    webview.postMessage('close');
  } else if (event.key === 'Tab' && !event.ctrlKey && !event.altKey && !event.metaKey && webview) {
    // Сюда попадаем, только если глобальное сочетание с Tab не зарегистрировалось.
    // Если фокус внутри виджета на его элементе, Tab должен переходить по элементам, а не открывать редактор.
    if (bridge.isTabFocus()) return;
    event.preventDefault();
    toggleEditor();
  } else if (event.code === 'Comma' && event.ctrlKey && !event.altKey && !event.shiftKey && !event.metaKey && webview) {
    // Сюда попадаем, только если глобальное сочетание Ctrl+, не зарегистрировалось.
    // Проверяем code, а не key: на русской раскладке на этой же клавише другая буква, а сочетание должно работать.
    event.preventDefault();
    toggleSettings();
  }
});
