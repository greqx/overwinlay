// Copyright (c) 2026 Greg
// SDK для виджетов. Подключается в странице виджета так:
//   <script src="https://overwinlay.local/overwinlay.js"></script>
// Общается с родительской страницей через postMessage; прямого доступа к хосту у виджета нет.
(function () {
  // Не перезаписываем существующий объект: скрипт могли подключить дважды или виджет объявил своё глобальное имя.
  if (window.Overwinlay) return;

  var HOST_ORIGIN = 'https://overwinlay.local';
  var SOURCE = 'overwinlay-widget';
  var REQUEST_TIMEOUT = 4000;
  // Каждому запросу даём возрастающий id, чтобы ответы хоста не перепутались между параллельными вызовами.
  var pending = new Map();
  var nextId = 1;

  window.addEventListener('message', function (event) {
    if (event.origin !== HOST_ORIGIN) return;
    var msg = event.data;
    if (!msg || msg.source !== 'overwinlay-host') return;
    // Чужие id и ответы на уже истёкшие запросы игнорируем: записи в pending уже нет.
    var entry = pending.get(msg.id);
    if (!entry) return;
    pending.delete(msg.id);
    clearTimeout(entry.timer);
    if (msg.ok) entry.resolve(msg.result);
    else entry.reject(new Error(msg.error || 'Запрос не выполнен'));
  });

  function request(method, params) {
    return new Promise(function (resolve, reject) {
      var id = nextId++;
      var timer = setTimeout(function () {
        // Удаляем запись до reject: поздний ответ уже не должен пытаться разрешить Promise.
        if (pending.delete(id)) reject(new Error('Overwinlay не отвечает.'));
      }, REQUEST_TIMEOUT);
      pending.set(id, { resolve: resolve, reject: reject, timer: timer });
      // Указываем конкретный origin хоста, а не '*': браузер не отдаст запрос сторонней странице, если виджет встроят куда-то ещё.
      window.parent.postMessage({ source: SOURCE, id: id, method: method, params: params || {} }, HOST_ORIGIN);
    });
  }

  // Уведомления не попадают в pending: для них не нужен ни ответ, ни таймаут.
  function notify(method, params) {
    window.parent.postMessage({ source: SOURCE, method: method, params: params || {} }, HOST_ORIGIN);
  }

  // Пока фокус стоит на элементе виджета, Tab переходит между его элементами,
  // а не открывает панель упорядочивания.
  var tabFocus = false;
  // Селектор и проверки ниже описаны в docs/sdk.md: меняете одно, обновите документацию.
  var FOCUSABLE = 'input, textarea, select, button, a[href], summary, [tabindex], [contenteditable]';

  function ownsTab(el) {
    if (!el || el === document.body || el === document.documentElement) return false;
    if (typeof el.matches !== 'function') return false;
    if (el.disabled) return false;
    // У contenteditable может не быть tabIndex, поэтому для него проверку ниже пропускаем.
    if (el.isContentEditable) return true;
    if (!el.matches(FOCUSABLE)) return false;
    // Отрицательный tabindex исключает элемент из порядка обхода, такой фокус Tab программе не нужен.
    return el.tabIndex >= 0;
  }

  function updateTabFocus() {
    var active = ownsTab(document.activeElement);
    // Шлём уведомление только при смене состояния, чтобы не дёргать C++ на каждое событие фокуса.
    if (active === tabFocus) return;
    tabFocus = active;
    notify('tabFocus', { active: active });
  }

  document.addEventListener('focusin', updateTabFocus);
  document.addEventListener('focusout', function () {
    // Даём браузеру сначала перенести фокус, потом проверяем заново.
    setTimeout(updateTabFocus, 0);
  });
  // Потеря фокуса в пользу страницы хоста (панели или настроек) завершает навигацию по виджету.
  // Событие приходит и при переключении на другое окно, и тогда Tab снова принадлежит программе.
  window.addEventListener('blur', function () {
    if (!tabFocus) return;
    tabFocus = false;
    notify('tabFocus', { active: false });
  });

  window.Overwinlay = {
    version: 1,
    // Открывает ссылку http(s) в браузере по умолчанию и скрывает оверлей.
    openExternal: function (url) {
      return request('openExternal', { url: String(url) });
    },
    // Скрывает оверлей.
    hide: function () {
      return request('hide');
    },
    // Открывает окно настроек (Ctrl+,).
    openSettings: function () {
      return request('openSettings');
    },
  };
})();
