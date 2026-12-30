// Copyright (c) 2026 Greg
// Слой виджетов на листе и панель упорядочивания по Tab.
function createEditor(webview) {
  const layer = document.getElementById('widgets');
  const grid = document.getElementById('panel-grid');
  const empty = document.getElementById('panel-empty');
  const count = document.getElementById('panel-count');
  const ghost = document.getElementById('ghost');
  const panel = document.getElementById('panel');
  const panelHead = document.getElementById('panel-head');
  const btnRefresh = document.getElementById('btn-refresh');
  const btnFolder = document.getElementById('btn-folder');

  // Минимумы не дают ручкам сжаться в точку, MAX_SIDE защищает от случайных координат из layout.json.
  const MIN_W = 80;
  const MIN_H = 60;
  const MAX_SIDE = 4000;
  // Восемь направлений изменения размера: углы и середины сторон, буквы совпадают со сторонами света.
  const HANDLE_DIRS = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'];
  // Иконка инлайновая, чтобы не зависеть от шрифтов и внешних файлов.
  const DELETE_ICON =
    '<svg viewBox="0 0 12 12" width="10" height="10" aria-hidden="true">' +
    '<path d="M2 2l8 8M10 2l-8 8" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/>' +
    '</svg>';

  let active = false;
  let widgets = [];
  let items = [];
  // uid присваивается при каждой загрузке раскладки заново: в layout.json хранятся только widget, координаты и размер.
  let nextUid = 1;
  let selected = null;
  let drag = null;
  let panelDrag = null;
  // Связь uid с DOM-узлом позволяет обновлять выделение и удалять элемент без перерисовки всего листа.
  const nodes = new Map();

  function clamp(value, lo, hi) {
    return Math.min(Math.max(value, lo), hi);
  }

  // Виртуальный хост отдаёт папку %APPDATA%\Overwinlay\widgets; id экранируем на случай пробелов и спецсимволов в имени папки.
  function widgetUrl(id) {
    return 'https://widgets.overwinlay.local/' + encodeURIComponent(id) + '/index.html';
  }

  function applyRect(node, item) {
    node.style.left = item.x + 'px';
    node.style.top = item.y + 'px';
    node.style.width = item.w + 'px';
    node.style.height = item.h + 'px';
  }

  function persist() {
    if (!webview) return;
    // Округляем перед сохранением: при перетаскивании координаты дробные, а в layout.json нужны целые пиксели.
    const data = {
      version: 1,
      items: items.map((item) => ({
        widget: item.widget,
        x: Math.round(item.x),
        y: Math.round(item.y),
        w: Math.round(item.w),
        h: Math.round(item.h),
      })),
    };
    webview.postMessage('save-layout:' + JSON.stringify(data));
  }

  function createNode(item) {
    const node = document.createElement('div');
    node.className = 'widget';
    node.dataset.uid = String(item.uid);
    applyRect(node, item);

    // Виджет живёт в iframe со своим origin https://widgets.overwinlay.local и общается с хостом только через postMessage.
    const frame = document.createElement('iframe');
    frame.className = 'widget-frame';
    frame.src = widgetUrl(item.widget);
    // Из хоста в iframe клавиатурой не входим: виджет сам сообщает, когда его элемент забрал Tab.
    frame.tabIndex = -1;
    frame.setAttribute('aria-hidden', 'true');
    node.appendChild(frame);

    // Защитный слой перехватывает мышь в редакторе; в обычном режиме CSS пропускает клики в iframe.
    const shield = document.createElement('div');
    shield.className = 'widget-shield';
    node.appendChild(shield);

    const del = document.createElement('button');
    del.type = 'button';
    del.className = 'widget-del';
    del.title = 'Удалить виджет';
    del.setAttribute('aria-label', 'Удалить виджет');
    del.innerHTML = DELETE_ICON;
    node.appendChild(del);

    // data-dir читает onDragMove, чтобы понять, какие стороны виджета двигать.
    for (const dir of HANDLE_DIRS) {
      const handle = document.createElement('div');
      handle.className = 'widget-handle handle-' + dir;
      handle.dataset.dir = dir;
      node.appendChild(handle);
    }
    return node;
  }

  function updateSelection() {
    // Сравниваем uid, а не сам узел: после renderAll DOM-элементы создаются заново.
    for (const [uid, node] of nodes) node.classList.toggle('selected', uid === selected);
  }

  function renderAll() {
    nodes.clear();
    layer.replaceChildren();
    // Собираем всё в DocumentFragment и вставляем одним вызовом: меньше перерасчётов вёрстки при загрузке.
    const frag = document.createDocumentFragment();
    for (const item of items) {
      const node = createNode(item);
      nodes.set(item.uid, node);
      frag.appendChild(node);
    }
    layer.appendChild(frag);
    updateSelection();
  }

  function removeItem(uid) {
    const index = items.findIndex((item) => item.uid === uid);
    if (index < 0) return;
    // Если удаляем элемент, который сейчас тащат, сначала отменяем жест: иначе pointermove продолжил бы менять уже удалённый item.
    if (drag && drag.item === items[index]) cancelDrag();
    items.splice(index, 1);
    const node = nodes.get(uid);
    if (node) node.remove();
    nodes.delete(uid);
    if (selected === uid) selected = null;
    updateSelection();
    persist();
  }

  // Панель перекрывает лист, поэтому по координатам проверяем, не бросили ли карточку поверх неё.
  function isOverPanel(x, y) {
    const el = document.elementFromPoint(x, y);
    return !!(el && el.closest && el.closest('#panel'));
  }

  function bindDrag() {
    // Слушаем window, а не сам элемент: при быстром движении указатель выходит за пределы виджета, а жест не должен оборваться.
    window.addEventListener('pointermove', onDragMove);
    window.addEventListener('pointerup', onDragEnd);
    window.addEventListener('pointercancel', onDragCancel);
    window.addEventListener('blur', onDragCancel);
  }

  function unbindDrag() {
    window.removeEventListener('pointermove', onDragMove);
    window.removeEventListener('pointerup', onDragEnd);
    window.removeEventListener('pointercancel', onDragCancel);
    window.removeEventListener('blur', onDragCancel);
  }

  // Возвращаем ghost и классы в исходное состояние в одном месте, чтобы отмена и успешное завершение не оставляли мусор.
  function cleanupDrag() {
    if (!drag) return;
    if (drag.node) drag.node.classList.remove('dragging');
    if (drag.card) drag.card.classList.remove('lifting');
    ghost.hidden = true;
    ghost.classList.remove('over-panel');
    ghost.replaceChildren();
    unbindDrag();
    drag = null;
  }

  function cancelDrag() {
    if (!drag) return;
    const item = drag.item;
    if (drag.node) {
      // Item менялся по мере движения, поэтому восстанавливаем снимок start, а не последнее положение.
      item.x = drag.start.x;
      item.y = drag.start.y;
      item.w = drag.start.w;
      item.h = drag.start.h;
      applyRect(drag.node, item);
    }
    cleanupDrag();
  }

  // translate3d двигает только композиторный слой, поэтому предпросмотр не вызывает перерасчёт вёрстки на каждом pointermove.
  function moveGhost(item, x, y) {
    ghost.style.transform =
      'translate3d(' + Math.round(x - item.w / 2) + 'px,' + Math.round(y - item.h / 2) + 'px,0)';
  }

  function startCreateDrag(card, widget, x, y) {
    const vw = window.innerWidth;
    const vh = window.innerHeight;
    // Размер берём из widget.json, но не больше экрана и не меньше минимума; координаты появятся при отпускании.
    const w = clamp(Number(widget.width) || 360, MIN_W, Math.max(MIN_W, vw));
    const h = clamp(Number(widget.height) || 220, MIN_H, Math.max(MIN_H, vh));
    const item = { widget: widget.id, x: 0, y: 0, w, h };

    ghost.replaceChildren();
    const frame = document.createElement('iframe');
    frame.src = widgetUrl(widget.id);
    frame.tabIndex = -1;
    frame.setAttribute('aria-hidden', 'true');
    ghost.appendChild(frame);
    ghost.style.width = w + 'px';
    ghost.style.height = h + 'px';
    ghost.classList.remove('over-panel');
    ghost.hidden = false;
    moveGhost(item, x, y);

    // Карточка в панели остаётся на месте и притухает, а ghost показывает будущий виджет.
    card.classList.add('lifting');
    drag = { kind: 'create', item, card };
    bindDrag();
  }

  // Центрируем новый виджет под курсором и прижимаем к экрану, чтобы он не оказался за границей листа.
  function dropCreate(base, x, y) {
    const vw = window.innerWidth;
    const vh = window.innerHeight;
    const w = clamp(base.w, MIN_W, Math.max(MIN_W, vw));
    const h = clamp(base.h, MIN_H, Math.max(MIN_H, vh));
    const item = {
      uid: nextUid++,
      widget: base.widget,
      w,
      h,
      x: clamp(Math.round(x - w / 2), 0, Math.max(0, vw - w)),
      y: clamp(Math.round(y - h / 2), 0, Math.max(0, vh - h)),
    };
    items.push(item);
    const node = createNode(item);
    nodes.set(item.uid, node);
    layer.appendChild(node);
    selected = item.uid;
    updateSelection();
    persist();
  }

  function onDragMove(event) {
    if (!drag) return;
    event.preventDefault();
    const d = drag;

    if (d.kind === 'create') {
      moveGhost(d.item, event.clientX, event.clientY);
      // Над панелью ghost становится полупрозрачным: отпускание там отменит создание.
      ghost.classList.toggle('over-panel', isOverPanel(event.clientX, event.clientY));
      return;
    }

    const dx = event.clientX - d.start.px;
    const dy = event.clientY - d.start.py;
    const vw = window.innerWidth;
    const vh = window.innerHeight;

    if (d.kind === 'move') {
      d.item.x = clamp(d.start.x + dx, 0, Math.max(0, vw - d.item.w));
      d.item.y = clamp(d.start.y + dy, 0, Math.max(0, vh - d.item.h));
    } else {
      // Для западной и северной стороны меняются и координаты, и размер: противоположный край должен остаться на месте.
      const s = d.start;
      let { x, y, w, h } = s;
      if (d.dir.includes('e')) w = clamp(s.w + dx, MIN_W, Math.max(MIN_W, vw - s.x));
      if (d.dir.includes('s')) h = clamp(s.h + dy, MIN_H, Math.max(MIN_H, vh - s.y));
      if (d.dir.includes('w')) {
        const right = s.x + s.w;
        x = clamp(s.x + dx, 0, right - MIN_W);
        w = right - x;
      }
      if (d.dir.includes('n')) {
        const bottom = s.y + s.h;
        y = clamp(s.y + dy, 0, bottom - MIN_H);
        h = bottom - y;
      }
      d.item.x = x;
      d.item.y = y;
      d.item.w = w;
      d.item.h = h;
    }
    applyRect(d.node, d.item);
  }

  function onDragEnd(event) {
    if (!drag) return;
    const d = drag;

    if (d.kind === 'create') {
      // Бросок поверх панели отменяет создание: пользователь передумал добавлять виджет.
      const overPanel = isOverPanel(event.clientX, event.clientY);
      cleanupDrag();
      if (!overPanel) dropCreate(d.item, event.clientX, event.clientY);
      return;
    }

    // Округляем итоговые координаты один раз в конце, чтобы в layout.json не попали дробные значения.
    const item = d.item;
    item.x = Math.round(item.x);
    item.y = Math.round(item.y);
    item.w = Math.round(item.w);
    item.h = Math.round(item.h);
    applyRect(d.node, item);
    cleanupDrag();
    persist();
  }

  function onDragCancel() {
    cancelDrag();
  }

  // Снимок start нужен и для отмены, и для расчёта смещения от исходной точки, а не от предыдущего pointermove.
  function startMoveDrag(node, item, event) {
    drag = {
      kind: 'move',
      item,
      node,
      start: { px: event.clientX, py: event.clientY, x: item.x, y: item.y },
    };
    node.classList.add('dragging');
    bindDrag();
  }

  function startResizeDrag(node, item, dir, event) {
    drag = {
      kind: 'resize',
      item,
      node,
      dir,
      start: { px: event.clientX, py: event.clientY, x: item.x, y: item.y, w: item.w, h: item.h },
    };
    node.classList.add('dragging');
    bindDrag();
  }

  layer.addEventListener('pointerdown', (event) => {
    // В обычном режиме слушатель не нужен: клики должны уходить прямо в iframe виджета.
    if (!active || drag || event.button !== 0) return;
    const node = event.target.closest('.widget');
    if (!node) return;
    const uid = Number(node.dataset.uid);
    const item = items.find((it) => it.uid === uid);
    if (!item) return;

    // Не даём клику уйти в родительскую страницу: иначе он мог бы закрыть оверлей.
    event.preventDefault();
    event.stopPropagation();

    // Кнопка удаления и ручки лежат внутри .widget, поэтому обрабатываем их до старта перемещения.
    if (event.target.closest('.widget-del')) {
      removeItem(uid);
      return;
    }

    if (selected !== uid) {
      selected = uid;
      updateSelection();
    }

    const handle = event.target.closest('.widget-handle');
    if (handle) startResizeDrag(node, item, handle.dataset.dir, event);
    else startMoveDrag(node, item, event);
  });

  grid.addEventListener('pointerdown', (event) => {
    // Карточку тянем в лист; если указатель ушёл на панель, создание отменится при отпускании.
    if (!active || drag || event.button !== 0) return;
    const card = event.target.closest('.card');
    if (!card) return;
    const widget = widgets.find((w) => w.id === card.dataset.id);
    if (!widget) return;
    event.preventDefault();
    startCreateDrag(card, widget, event.clientX, event.clientY);
  });

  // Клик по пустому месту снимает выделение. Фаза capture нужна, чтобы это сработало раньше обработчиков виджета.
  document.addEventListener(
    'pointerdown',
    (event) => {
      if (!active || drag || event.button !== 0) return;
      const target = event.target;
      if (target instanceof Element && (target.closest('.widget') || target.closest('#panel'))) return;
      if (selected !== null) {
        selected = null;
        updateSelection();
      }
    },
    true
  );

  window.addEventListener('keydown', (event) => {
    if (!active || drag) return;
    // Backspace тоже удаляет: на многих клавиатурах он под рукой, а поле ввода внутри виджета сюда не попадает, фокус остаётся в iframe.
    if (event.key !== 'Delete' && event.key !== 'Backspace') return;
    if (selected === null) return;
    event.preventDefault();
    removeItem(selected);
  });

  // Предпросмотр рисуем в натуральную величину из widget.json и масштабируем через transform:
  // так iframe не пересчитывает вёрстку под маленькую карточку.
  function fitPreviews() {
    if (!active) return;
    for (const card of grid.querySelectorAll('.card')) {
      const widget = widgets.find((w) => w.id === card.dataset.id);
      const preview = card.querySelector('.card-preview');
      const frame = preview && preview.querySelector('iframe');
      if (!widget || !frame) continue;
      const box = preview.getBoundingClientRect();
      if (!box.width || !box.height) continue;
      const w = Math.max(1, Number(widget.width) || 360);
      const h = Math.max(1, Number(widget.height) || 220);
      const scale = Math.min(box.width / w, box.height / h);
      frame.style.width = w + 'px';
      frame.style.height = h + 'px';
      frame.style.transform = 'translate(-50%, -50%) scale(' + scale + ')';
    }
  }

  // При каждом открытии панели пересоздаём iframe предпросмотра: так виджет показывает актуальные данные из файлов.
  function renderCards() {
    grid.replaceChildren();
    const has = widgets.length > 0;
    empty.hidden = has;
    grid.hidden = !has;
    count.textContent = has ? String(widgets.length) : '';
    if (!has) return;

    const frag = document.createDocumentFragment();
    for (const widget of widgets) {
      const card = document.createElement('div');
      card.className = 'card';
      card.dataset.id = widget.id;

      const preview = document.createElement('div');
      preview.className = 'card-preview';

      const frame = document.createElement('iframe');
      frame.src = widgetUrl(widget.id);
      frame.tabIndex = -1;
      frame.setAttribute('aria-hidden', 'true');
      preview.appendChild(frame);

      const name = document.createElement('div');
      name.className = 'card-name';
      name.textContent = widget.name || widget.id;
      name.title = widget.name || widget.id;

      card.append(preview, name);
      frag.appendChild(card);
    }
    grid.appendChild(frag);
    // Ждём кадр отрисовки, чтобы карточки уже получили размеры в DOM до расчёта масштаба.
    requestAnimationFrame(fitPreviews);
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

  // Панель позиционируется фиксированно после первого перетаскивания; до этого она центрируется гридом.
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

  panelHead.addEventListener('pointerdown', (event) => {
    if (!active || panelDrag || event.button !== 0) return;
    event.preventDefault();
    // Убираем панель из центрированной ячейки и фиксируем там, где она сейчас стоит.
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

  btnRefresh.addEventListener('click', () => {
    if (webview) webview.postMessage('scan-widgets');
  });

  btnFolder.addEventListener('click', () => {
    if (webview) webview.postMessage('open-widgets-folder');
  });

  window.addEventListener('resize', () => {
    if (!active) return;
    // После смены разрешения пересчитываем масштаб карточек и не даём панели уехать за край экрана.
    fitPreviews();
    keepPanelOnScreen();
  });

  function setActive(on) {
    on = !!on;
    if (active === on) return;
    active = on;
    cancelDrag();
    if (on) {
      document.body.classList.add('editing');
      renderCards();
      // Заново просим список виджетов: пользователь мог добавить папку, пока панель была закрыта.
      if (webview) webview.postMessage('scan-widgets');
    } else {
      // Сбрасываем выделение и позицию панели, чтобы следующее открытие начиналось с чистого состояния.
      selected = null;
      updateSelection();
      resetPanelPosition();
      document.body.classList.remove('editing');
      // Удаляем iframe предпросмотра, чтобы их скрипты не работали, пока панель скрыта.
      grid.replaceChildren();
      empty.hidden = true;
    }
  }

  function setLayout(raw) {
    cancelDrag();
    items = [];
    nodes.clear();
    layer.replaceChildren();
    selected = null;

    // layout.json могли повредить или отредактировать вручную, поэтому каждое поле проверяем по типу и ограничиваем диапазон.
    let data = null;
    if (raw) {
      try {
        data = JSON.parse(raw);
      } catch {
        data = null;
      }
    }
    const list = data && Array.isArray(data.items) ? data.items : [];
    for (const entry of list) {
      // Записи без строкового widget пропускаем, остальные чиним значениями по умолчанию.
      if (!entry || typeof entry.widget !== 'string' || !entry.widget) continue;
      const w = Number.isFinite(entry.w) ? clamp(entry.w, MIN_W, MAX_SIDE) : 360;
      const h = Number.isFinite(entry.h) ? clamp(entry.h, MIN_H, MAX_SIDE) : 220;
      const x = Number.isFinite(entry.x) ? Math.max(0, entry.x) : 0;
      const y = Number.isFinite(entry.y) ? Math.max(0, entry.y) : 0;
      items.push({
        uid: nextUid++,
        widget: entry.widget,
        x: Math.round(x),
        y: Math.round(y),
        w: Math.round(w),
        h: Math.round(h),
      });
    }
    renderAll();
  }

  function setWidgets(list) {
    // Если панель открыта, сразу перерисовываем карточки после сканирования папки.
    widgets = Array.isArray(list) ? list.filter((w) => w && typeof w.id === 'string' && w.id) : [];
    if (active) renderCards();
  }

  return {
    toggle() {
      setActive(!active);
    },
    setActive,
    setLayout,
    setWidgets,
    isActive() {
      return active;
    },
  };
}
