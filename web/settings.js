// Copyright (c) 2026 Greg
// Диалог по Ctrl+,: сочетание клавиш, сила размытия, запуск при входе.
function createSettings(webview) {
  const panel = document.getElementById('settings-panel');
  const head = document.getElementById('settings-head');
  const hotkeyDisplay = document.getElementById('hotkey-display');
  const btnHotkey = document.getElementById('btn-hotkey');
  const hotkeyError = document.getElementById('hotkey-error');
  const blurRange = document.getElementById('blur-range');
  const blurValue = document.getElementById('blur-value');
  const autostartToggle = document.getElementById('autostart-toggle');
  const autostartError = document.getElementById('autostart-error');
  const btnDone = document.getElementById('btn-settings-done');

  // Коды модификаторов: Shift, Ctrl, Alt и три варианта Win (левая, правая, общая).
  const MODIFIER_KEYS = [16, 17, 18, 91, 92, 93];
  // Имена должны совпадать с KeyName() в overlay.cpp, иначе подпись в настройках изменится после сохранения.
  const KEY_NAMES = {
    8: 'Backspace', 9: 'Tab', 13: 'Enter', 27: 'Esc', 32: 'Space',
    33: 'PageUp', 34: 'PageDown', 35: 'End', 36: 'Home',
    37: 'Left', 38: 'Up', 39: 'Right', 40: 'Down', 45: 'Insert', 46: 'Delete',
    186: ';', 187: '=', 188: ',', 189: '-', 190: '.', 191: '/', 192: '`',
    219: '[', 220: '\\', 221: ']', 222: "'",
  };

  let active = false;
  // label хранит подпись, подтверждённую C++: её возвращаем, если запись отменили или новое сочетание занято.
  let label = '';
  let recording = false;
  // busy не даёт отправить второй set-hotkey, пока C++ не ответил на первый.
  let busy = false;
  let panelDrag = null;

  function clamp(value, lo, hi) {
    return Math.min(Math.max(value, lo), hi);
  }

  // event.keyCode устарел, но в WebView2 стабильно отдаёт виртуальные коды Windows, которые ждёт RegisterHotKey.
  function keyName(code) {
    if ((code >= 48 && code <= 57) || (code >= 65 && code <= 90)) return String.fromCharCode(code);
    if (code >= 112 && code <= 135) return 'F' + (code - 111);
    return KEY_NAMES[code] || 'Клавиша';
  }

  // Порядок тот же, что в FormatHotkeyLabel() в overlay.cpp: живая подпись и ответ хоста выглядят одинаково.
  function modifiersOf(event) {
    let text = '';
    if (event.ctrlKey) text += 'Ctrl+';
    if (event.altKey) text += 'Alt+';
    if (event.shiftKey) text += 'Shift+';
    if (event.metaKey) text += 'Win+';
    return text;
  }

  function showHotkey(text, live) {
    hotkeyDisplay.textContent = text;
    hotkeyDisplay.classList.toggle('recording', !!live);
  }

  function showRecordError(text) {
    hotkeyError.textContent = text || '';
    hotkeyError.hidden = !text;
  }

  function stopListening() {
    window.removeEventListener('keydown', onRecordKey, true);
    window.removeEventListener('keyup', onRecordKey, true);
  }

  function startRecording() {
    if (!active || recording) return;
    recording = true;
    busy = false;
    showRecordError('');
    btnHotkey.textContent = 'Отмена';
    btnHotkey.disabled = false;
    showHotkey('Нажмите клавиши…', true);
    // Сначала C++ снимает глобальные сочетания, иначе Esc, Tab и Ctrl+, перехватил бы хост и страница их не увидела.
    if (webview) webview.postMessage('hotkey-record-start');
    // Фаза capture нужна, чтобы перехватить клавишу раньше обработчиков окна.
    window.addEventListener('keydown', onRecordKey, true);
    window.addEventListener('keyup', onRecordKey, true);
  }

  function cancelRecording() {
    if (!recording) return;
    recording = false;
    busy = false;
    stopListening();
    btnHotkey.textContent = 'Изменить';
    btnHotkey.disabled = false;
    showRecordError('');
    showHotkey(label, false);
    // C++ заново регистрирует прежние глобальные сочетания, а страница возвращает сохранённую подпись.
    if (webview) webview.postMessage('hotkey-record-cancel');
  }

  function onRecordKey(event) {
    if (!recording) return;
    // Гасим и keydown, и keyup, чтобы браузер не выполнил действие по отпусканию клавиши.
    event.preventDefault();
    event.stopPropagation();
    event.stopImmediatePropagation();
    if (event.type === 'keyup') return;
    if (busy) return;

    const code = event.keyCode;
    if (MODIFIER_KEYS.includes(code)) {
      // Показываем, какие модификаторы уже зажаты.
      showHotkey(modifiersOf(event) + '…', true);
      return;
    }
    // Esc отменяет запись, а не закрывает настройки: глобальный Esc на время записи снят.
    if (code === 27) {
      cancelRecording();
      return;
    }

    // Биты совпадают с MOD_* из RegisterHotKey: Alt=1, Ctrl=2, Shift=4, Win=8.
    const mods = (event.ctrlKey ? 2 : 0) | (event.altKey ? 1 : 0) |
      (event.shiftKey ? 4 : 0) | (event.metaKey ? 8 : 0);
    // Маска 0x0B: Ctrl, Alt и Win. Без них сочетание перехватывало бы обычный ввод.
    if (!(mods & 0x0B)) {
      showHotkey(modifiersOf(event) + keyName(code), true);
      showRecordError('Нажмите клавишу вместе с Ctrl, Alt или Win.');
      return;
    }
    if (!code) return;

    // Пока C++ проверяет и регистрирует сочетание, кнопка заблокирована, чтобы не отправить второй запрос.
    showHotkey(modifiersOf(event) + keyName(code), true);
    busy = true;
    btnHotkey.disabled = true;
    if (webview) webview.postMessage('set-hotkey:' + mods + ':' + code);
  }

  function onHotkeyResult(msg) {
    // Ответ мог прийти после закрытия настроек: тогда запись уже отменена и менять интерфейс не нужно.
    if (!recording) return;
    recording = false;
    busy = false;
    stopListening();
    btnHotkey.textContent = 'Изменить';
    btnHotkey.disabled = false;
    if (msg.ok && msg.label) {
      label = msg.label;
      showHotkey(label, false);
      showRecordError('');
    } else {
      // При ошибке C++ уже восстановил прежнее сочетание, поэтому показываем старую подпись.
      showHotkey(label, false);
      showRecordError('Это сочетание уже занято. Выберите другое.');
    }
  }

  // CSS-переменная --blur управляет размытием сразу, а в settings.json значение попадёт только на событие change.
  function applyBlur(value) {
    const px = clamp(Math.round(Number(value) || 0), 0, 80);
    document.documentElement.style.setProperty('--blur', px + 'px');
    blurRange.value = String(px);
    blurValue.textContent = String(px);
  }

  function onBlurInput() {
    applyBlur(blurRange.value);
  }

  // Сохраняем на отпускание ползунка, а не на каждое движение: иначе settings.json писался бы десятки раз в секунду.
  function onBlurChange() {
    const px = Number(blurRange.value) || 0;
    if (webview) webview.postMessage('set-blur:' + px);
  }

  function onAutostartChange() {
    const want = autostartToggle.checked;
    autostartError.hidden = true;
    // Блокируем переключатель до ответа C++: фактическое состояние реестра может отличаться от запрошенного.
    autostartToggle.disabled = true;
    if (webview) webview.postMessage('set-autostart:' + (want ? '1' : '0'));
    else autostartToggle.disabled = false;
  }

  function onAutostartResult(msg) {
    autostartToggle.disabled = false;
    autostartToggle.checked = !!msg.enabled;
    if (msg.ok) {
      autostartError.hidden = true;
    } else {
      autostartError.textContent = 'Не удалось изменить автозапуск.';
      autostartError.hidden = false;
    }
  }

  // JSON приходит строкой; при ошибке разбора оставляем текущие значения, а не сбрасываем окно настроек.
  function applySettings(raw) {
    let data = null;
    try {
      data = JSON.parse(raw);
    } catch {
      data = null;
    }
    if (!data) return;
    if (data.hotkey && typeof data.hotkey.label === 'string') {
      label = data.hotkey.label;
      if (!recording) showHotkey(label, false);
    }
    if (Number.isFinite(data.blur)) applyBlur(data.blur);
    autostartToggle.checked = !!data.autostart;
  }

  function endPanelDrag() {
    panelDrag = null;
    panel.classList.remove('dragging');
    window.removeEventListener('pointermove', onPanelMove);
    window.removeEventListener('pointerup', endPanelDrag);
    window.removeEventListener('pointercancel', endPanelDrag);
    window.removeEventListener('blur', endPanelDrag);
  }

  function resetPanelPosition() {
    endPanelDrag();
    panel.style.position = '';
    panel.style.left = '';
    panel.style.top = '';
    panel.style.transform = '';
  }

  function keepPanelOnScreen() {
    if (!panel.style.left) return;
    const rect = panel.getBoundingClientRect();
    const left = clamp(parseFloat(panel.style.left) || 0, 0, Math.max(0, window.innerWidth - rect.width));
    const top = clamp(parseFloat(panel.style.top) || 0, 0, Math.max(0, window.innerHeight - rect.height));
    panel.style.left = left + 'px';
    panel.style.top = top + 'px';
  }

  function onPanelMove(event) {
    if (!panelDrag) return;
    const rect = panel.getBoundingClientRect();
    const left = clamp(panelDrag.left + event.clientX - panelDrag.px, 0, Math.max(0, window.innerWidth - rect.width));
    const top = clamp(panelDrag.top + event.clientY - panelDrag.py, 0, Math.max(0, window.innerHeight - rect.height));
    panel.style.left = left + 'px';
    panel.style.top = top + 'px';
  }

  head.addEventListener('pointerdown', (event) => {
    if (!active || panelDrag || event.button !== 0) return;
    event.preventDefault();
    const rect = panel.getBoundingClientRect();
    panel.style.position = 'fixed';
    panel.style.transform = 'none';
    panel.style.left = rect.left + 'px';
    panel.style.top = rect.top + 'px';
    panelDrag = { px: event.clientX, py: event.clientY, left: rect.left, top: rect.top };
    panel.classList.add('dragging');
    window.addEventListener('pointermove', onPanelMove);
    window.addEventListener('pointerup', endPanelDrag);
    window.addEventListener('pointercancel', endPanelDrag);
    window.addEventListener('blur', endPanelDrag);
  });

  btnHotkey.addEventListener('click', () => {
    if (recording) cancelRecording();
    else startRecording();
  });

  blurRange.addEventListener('input', onBlurInput);
  blurRange.addEventListener('change', onBlurChange);
  autostartToggle.addEventListener('change', onAutostartChange);
  btnDone.addEventListener('click', () => setActive(false));

  window.addEventListener('resize', () => {
    if (active) keepPanelOnScreen();
  });

  function setActive(on) {
    on = !!on;
    if (active === on) return;
    active = on;
    if (on) {
      // При открытии прячем старые ошибки и показываем подпись, подтверждённую C++.
      showRecordError('');
      autostartError.hidden = true;
      showHotkey(label, false);
      document.body.classList.add('settings-open');
    } else {
      // При закрытии отменяем запись и возвращаем панель в центр, чтобы глобальные сочетания восстановились.
      cancelRecording();
      resetPanelPosition();
      document.body.classList.remove('settings-open');
    }
  }

  return {
    toggle() {
      setActive(!active);
    },
    setActive,
    applySettings,
    onHotkeyResult,
    onAutostartResult,
    isActive() {
      return active;
    },
    isRecording() {
      return recording;
    },
  };
}
