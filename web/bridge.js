// Copyright (c) 2026 Greg
// Сторона хоста в мосте виджетов: виджеты общаются с ней через window.postMessage
// (их SDK отдаётся по адресу https://overwinlay.local/overwinlay.js).
function createBridge(webview, handlers) {
  // Источники сравниваем строго: postMessage принимает сообщения из любого окна, и без проверки чужой iframe мог бы управлять оверлеем.
  const HOST_ORIGIN = 'https://overwinlay.local';
  const WIDGET_ORIGIN = 'https://widgets.overwinlay.local';
  const SOURCE = 'overwinlay-widget';
  let tabFocus = false;

  function setTabFocus(active) {
    active = !!active;
    // Храним последнее отправленное значение, чтобы не слать widget-tab на каждое событие фокуса внутри виджета.
    if (tabFocus === active) return;
    tabFocus = active;
    if (webview) webview.postMessage('widget-tab:' + (active ? '1' : '0'));
  }

  // new URL нормализует адрес и отсекает javascript:, file: и относительные ссылки; лимит длины совпадает с C++.
  function isExternalHttpUrl(value) {
    if (typeof value !== 'string' || value.length > 2048) return false;
    try {
      const url = new URL(value);
      return url.protocol === 'http:' || url.protocol === 'https:';
    } catch {
      return false;
    }
  }

  // Ответ уходит ровно тому окну и на тот origin, откуда пришёл запрос, чтобы данные не попали чужому iframe.
  function reply(source, origin, id, ok, payload) {
    const message = { source: 'overwinlay-host', id, ok };
    if (ok) message.result = payload;
    else message.error = payload || 'Запрос не выполнен';
    source.postMessage(message, origin);
  }

  // Ничего не возвращает: неизвестные методы всё равно получают ответ с ошибкой,
  // а сообщения без id (например, tabFocus) обрабатываются молча.
  function dispatch(method, params) {
    params = params || {};
    switch (method) {
      case 'openExternal': {
        const url = params.url;
        // Проверяем здесь для быстрого ответа, но C++ проверит ещё раз перед ShellExecute.
        if (!isExternalHttpUrl(url)) return { ok: false, error: 'Открывать можно только ссылки http:// и https://.' };
        if (webview) webview.postMessage('open-url:' + url);
        return { ok: true, result: true };
      }
      case 'hide': {
        // Скрытие и настройки выполняет родительская страница: так панели и захват Tab сбрасываются в одном месте.
        if (handlers.onHide) handlers.onHide();
        return { ok: true, result: true };
      }
      case 'openSettings': {
        if (handlers.onOpenSettings) handlers.onOpenSettings();
        return { ok: true, result: true };
      }
      default:
        return { ok: false, error: 'Неизвестный метод: ' + String(method) };
    }
  }

  window.addEventListener('message', (event) => {
    // Мост доступен только iframe наших виджетов.
    if (event.origin !== WIDGET_ORIGIN) return;
    // Свои же сообщения, отправленные родительской страницей самой себе, запросами виджета не считаем.
    if (event.source === window) return;
    const msg = event.data;
    // Метка source защищает от случайных объектов, которые шлют другие скрипты на том же хосте.
    if (!msg || typeof msg !== 'object' || msg.source !== SOURCE) return;

    if (msg.method === 'tabFocus') {
      // Уведомление без id: ответ не нужен, иначе очередь pending в SDK росла бы на каждое перемещение фокуса.
      setTabFocus(!!(msg.params && msg.params.active));
      return;
    }

    // Запросы без числового id считаем уведомлениями и не отвечаем, чтобы не слать ответ в никуда.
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
