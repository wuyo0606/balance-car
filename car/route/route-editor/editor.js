(() => {
  const CPM = 11666.7;
  const T90 = 1830;
  const SCALE = 2.5;
  const OX = 80, OY = 660;

  const DEFAULT_POINTS = [
    { x: 0, y: 0 },
    { x: 0, y: 60 },
    { x: 30, y: 60 },
    { x: 30, y: 120 },
    { x: -5, y: 120 },
    { x: 15.52, y: 176.38 },
  ];

  const SEQ2_POINTS = [
    { x: 0, y: 200 },
    { x: 0, y: 140 },
    { x: -30, y: 140 },
    { x: -30, y: 80 },
    { x: 20, y: 80 },
    { x: 20, y: 20 },
  ];

  const SEQ2_STEPS = [
    { type: 'move', cm: 60, counts: 7000, label: '后退60' },
    { type: 'turn', deg: -90, counts: 1830, label: '左转90' },
    { type: 'move', cm: 30, counts: 3500, label: '后退30' },
    { type: 'turn', deg: 90, counts: 1830, label: '右转90' },
    { type: 'move', cm: 60, counts: 7000, label: '后退60' },
    { type: 'turn', deg: 90, counts: 1830, label: '右转90' },
    { type: 'move', cm: 50, counts: 5833, label: '后退50' },
    { type: 'turn', deg: -90, counts: 1830, label: '左转90' },
    { type: 'move', cm: 60, counts: 7000, label: '后退60' },
  ];

  const map = document.getElementById('map');
  const rowsEl = document.getElementById('rows');
  const outEl = document.getElementById('out');
  const summaryEl = document.getElementById('summary');
  const statusEl = document.getElementById('status');
  const lockEl = document.getElementById('lockValues');
  const overlayEl = document.getElementById('overlay2');

  let points = DEFAULT_POINTS.map((p) => ({ ...p }));
  let delays = [];
  let selected = -1;
  let drag = null;
  let locked = true;
  let frozen = null;
  let mode = 'seq1';
  let overlay2 = true;
  let overlayPts = [];
  let overlayManual = false;
  let dragOverlay = null;

  const X = (x) => OX + (x + 80) * SCALE;
  const Y = (y) => OY - (y + 20) * SCALE;
  const WX = (x) => (x - OX) / SCALE - 80;
  const WY = (y) => (OY - y) / SCALE - 20;
  const round = (v, n = 1) => Number(v.toFixed(n));
  const norm = (d) => {
    let v = ((d + 180) % 360 + 360) % 360 - 180;
    if (v === -180) v = 180;
    return v;
  };

  /*
   * updateDelays=false：只算几何，不动延时数组。
   * 拖图固定数值时用这个，避免改数。
   */
  function analyze(updateDelays = true) {
    const steps = [];
    const segs = [];
    const turns = [];
    let prevHeading = 90;

    for (let i = 0; i < points.length - 1; i++) {
      const a = points[i], b = points[i + 1];
      const dx = b.x - a.x, dy = b.y - a.y;
      const len = Math.hypot(dx, dy);
      const heading = Math.atan2(dy, dx) * 180 / Math.PI;

      if (i === 0) {
        const t = norm(prevHeading - heading);
        if (Math.abs(t) > 0.05) {
          turns.push({ x: a.x, y: a.y, deg: t, at: 0 });
          steps.push({ type: 'turn', deg: t, counts: Math.round(Math.abs(t) / 90 * T90) });
        }
      } else {
        const t = norm(prevHeading - heading);
        turns.push({ x: a.x, y: a.y, deg: t, at: i });
        steps.push({ type: 'turn', deg: t, counts: Math.round(Math.abs(t) / 90 * T90) });
      }

      segs.push({ a, b, len, heading, index: i });
      steps.push({ type: 'move', cm: len, counts: Math.round(len / 100 * CPM) });
      prevHeading = heading;
    }

    if (updateDelays) {
      while (delays.length < steps.length) delays.push(200);
      delays = delays.slice(0, steps.length);
      if (steps.length) delays[steps.length - 1] = 0;
    }

    return { steps, segs, turns };
  }

  function geometry() {
    if (mode === 'seq2') {
      const segs = [];
      const turns = [];
      for (let i = 0; i < points.length - 1; i++) {
        const a = points[i], b = points[i + 1];
        const len = Math.hypot(b.x - a.x, b.y - a.y);
        segs.push({ a, b, len, index: i });
      }
      for (let i = 1; i < points.length - 1; i++) {
        turns.push({ x: points[i].x, y: points[i].y, at: i });
      }
      return { segs, turns };
    }
    return analyze(false);
  }

  function computeOverlayPts() {
    if (points.length < 2) return [];
    const last = points[points.length - 1];
    const prev = points[points.length - 2];
    let x = last.x, y = last.y;
    let heading = Math.atan2(last.y - prev.y, last.x - prev.x) * 180 / Math.PI;
    const arr = [{ x, y }];

    for (const s of SEQ2_STEPS) {
      if (s.type === 'move') {
        const cm = -s.cm;              /* 连贯2 是后退 */
        x += cm * Math.cos(heading * Math.PI / 180);
        y += cm * Math.sin(heading * Math.PI / 180);
        arr.push({ x, y });
      } else {
        heading -= s.deg;
      }
    }
    return arr;
  }

  function ensureOverlay() {
    if (!overlay2 || mode === 'seq2') return;
    if (!overlayPts.length || !overlayManual) overlayPts = computeOverlayPts();
  }

  function getData() {
    if (mode === 'seq2') return frozen;
    if (locked) {
      if (!frozen) frozen = analyze(true);
      return frozen;
    }
    return analyze(true);
  }

  function labelFor(step) {
    if (step.label) return step.label;
    if (step.type === 'move') return `前进${round(step.cm)}cm`;
    if (step.deg > 0) return `右转${round(step.deg)}°`;
    return `左转${round(Math.abs(step.deg))}°`;
  }

  function render() {
    const geom = geometry();           // 图形永远跟当前点
    const data = getData();            // 数值可锁

    const parts = [];
    parts.push(`<defs>
      <marker id="arrow" markerWidth="10" markerHeight="10" refX="8" refY="3" orient="auto" markerUnits="strokeWidth">
        <path d="M0,0 L0,6 L9,3 z" fill="#4de2c0"></path>
      </marker>
      <marker id="arrow-red" markerWidth="10" markerHeight="10" refX="8" refY="3" orient="auto" markerUnits="strokeWidth">
        <path d="M0,0 L0,6 L9,3 z" fill="#ff5c5c"></path>
      </marker>
    </defs>`);

    for (let gx = -80; gx <= 200; gx += 20) {
      parts.push(`<line x1="${X(gx)}" y1="${Y(240)}" x2="${X(gx)}" y2="${Y(-20)}" stroke="#1d2932" stroke-width="1"/>`);
      parts.push(`<text x="${X(gx)}" y="${Y(-20) + 14}" fill="#5e7481" font-size="9" font-family="Consolas" text-anchor="middle">${gx}</text>`);
    }
    for (let gy = -20; gy <= 240; gy += 20) {
      parts.push(`<line x1="${X(-80)}" y1="${Y(gy)}" x2="${X(200)}" y2="${Y(gy)}" stroke="#1d2932" stroke-width="1"/>`);
      parts.push(`<text x="${X(-80) - 8}" y="${Y(gy) + 3}" fill="#5e7481" font-size="9" font-family="Consolas" text-anchor="end">${gy}</text>`);
    }

    const moveSteps = data.steps.filter((s) => s.type === 'move');
    const turnSteps = data.steps.filter((s) => s.type === 'turn');

    // 线跟当前几何；标签用锁定的数值
    geom.segs.forEach((s, idx) => {
      const m = moveSteps[idx] || { cm: s.len, counts: Math.round(s.len / 100 * CPM) };
      parts.push(`<line x1="${X(s.a.x)}" y1="${Y(s.a.y)}" x2="${X(s.b.x)}" y2="${Y(s.b.y)}" stroke="#4de2c0" stroke-width="2.4" marker-end="url(#arrow)"/>`);
      const mx = X((s.a.x + s.b.x) / 2);
      const my = Y((s.a.y + s.b.y) / 2);
      parts.push(`<text x="${mx}" y="${my - 9}" fill="#b9ffec" font-size="11" font-family="Microsoft YaHei" text-anchor="middle">${round(m.cm)}cm · ${m.counts}</text>`);
    });

    geom.turns.forEach((t, idx) => {
      const tv = turnSteps[idx] || t;
      if (Math.abs(tv.deg) < 0.05) return;
      const cx = X(t.x), cy = Y(t.y);
      const color = tv.deg > 0 ? '#ffcf5a' : '#ff9f6a';
      parts.push(`<circle cx="${cx}" cy="${cy}" r="4" fill="none" stroke="${color}" stroke-width="1.4"/>`);
      parts.push(`<text x="${cx + 9}" y="${cy - 8}" fill="${color}" font-size="10" font-family="Microsoft YaHei">${tv.deg > 0 ? '右转' : '左转'}${round(Math.abs(tv.deg))}°</text>`);
    });

    // 连贯2 红线，从连贯1终点开始，叠在青线上面；红线点可拖
    ensureOverlay();
    if (overlay2 && mode !== 'seq2' && overlayPts.length > 1) {
      for (let i = 0; i < overlayPts.length - 1; i++) {
        const a = overlayPts[i], b = overlayPts[i + 1];
        const st = SEQ2_STEPS.filter((s) => s.type === 'move')[i];
        parts.push(`<line x1="${X(a.x)}" y1="${Y(a.y)}" x2="${X(b.x)}" y2="${Y(b.y)}" stroke="#ff5c5c" stroke-width="2.8" marker-end="url(#arrow-red)"/>`);
        if (st) {
          const mx = X((a.x + b.x) / 2), my = Y((a.y + b.y) / 2);
          parts.push(`<text x="${mx}" y="${my + 14}" fill="#ff8d8d" font-size="10" font-family="Microsoft YaHei" text-anchor="middle">${st.label}</text>`);
        }
      }
      const turns = SEQ2_STEPS.filter((s) => s.type === 'turn');
      turns.forEach((t, i) => {
        const p = overlayPts[i + 1];
        if (!p) return;
        parts.push(`<text x="${X(p.x) + 9}" y="${Y(p.y) + 14}" fill="#ffb0b0" font-size="10" font-family="Microsoft YaHei">${t.label}</text>`);
      });
      overlayPts.forEach((p, i) => {
        parts.push(`<circle data-overlay-point="${i}" cx="${X(p.x)}" cy="${Y(p.y)}" r="5" fill="#ff5c5c" stroke="#08110f" stroke-width="2" style="cursor:grab"/>`);
      });
      const end = overlayPts[overlayPts.length - 1];
      parts.push(`<text x="${X(end.x) + 9}" y="${Y(end.y) + 4}" fill="#ff9a9a" font-size="10" font-family="Microsoft YaHei">连贯2终点</text>`);
    }

    points.forEach((p, i) => {
      const isStart = i === 0;
      const color = isStart ? '#58e08a' : (i === selected ? '#ffcf5a' : '#4de2c0');
      const r = i === selected ? 8 : 6;
      parts.push(`<circle data-point="${i}" cx="${X(p.x)}" cy="${Y(p.y)}" r="${r}" fill="${color}" stroke="#08110f" stroke-width="2" style="cursor:${isStart ? 'default' : 'grab'}"/>`);
      if (isStart) parts.push(`<text x="${X(p.x) + 10}" y="${Y(p.y) + 4}" fill="#8af0b0" font-size="11" font-family="Microsoft YaHei">起点</text>`);
    });

    map.innerHTML = parts.join('');
    renderTable(data);
    const modeText = mode === 'seq2' ? '连贯2（数值锁定）' : (locked ? '连贯1 · 数值锁定' : '连贯1 · 数值随拖动更新');
    statusEl.textContent = selected >= 0
      ? `选中航点 ${selected} · ${modeText}`
      : (mode === 'seq2' ? '连贯2：拖图不改数' : (locked ? '连贯1：固定数值，青/红线都可拖' : '连贯1：数值随拖动更新'));
    lockEl.checked = locked;
    lockEl.disabled = mode === 'seq2';
    overlayEl.checked = overlay2;
  }

  function renderTable(data) {
    rowsEl.innerHTML = data.steps.map((s, i) => {
      const val = s.type === 'move' ? `${round(s.cm)} cm` : `${s.deg > 0 ? '+' : ''}${round(s.deg)}°`;
      return `<tr class="${i === selected ? 'sel' : ''}">
        <td>${i + 1}</td>
        <td>${labelFor(s)}</td>
        <td>${val}</td>
        <td>${s.counts}</td>
        <td><input data-delay="${i}" type="number" min="0" step="50" value="${delays[i] ?? 0}"></td>
      </tr>`;
    }).join('');

    rowsEl.querySelectorAll('[data-delay]').forEach((input) => {
      input.addEventListener('change', () => {
        delays[Number(input.dataset.delay)] = Math.max(0, Number(input.value) || 0);
        render();
      });
    });

    const totalDist = data.steps.filter((s) => s.type === 'move').reduce((a, s) => a + s.cm, 0);
    summaryEl.textContent = `${data.steps.length} 步 · 距离 ${round(totalDist)}cm`;
  }

  function toWorld(evt) {
    const pt = map.createSVGPoint();
    pt.x = evt.clientX;
    pt.y = evt.clientY;
    const p = pt.matrixTransform(map.getScreenCTM().inverse());
    return { x: WX(p.x), y: WY(p.y) };
  }

  map.addEventListener('pointerdown', (e) => {
    const oc = e.target.closest('[data-overlay-point]');
    if (oc) {
      dragOverlay = Number(oc.dataset.overlayPoint);
      overlayManual = true;
      selected = -1;
      map.setPointerCapture(e.pointerId);
      e.preventDefault();
      render();
      return;
    }

    const c = e.target.closest('[data-point]');
    if (!c) return;
    const i = Number(c.dataset.point);
    selected = i;
    if (i > 0) {
      drag = i;
      map.setPointerCapture(e.pointerId);
      e.preventDefault();
    }
    render();
  });

  map.addEventListener('pointermove', (e) => {
    if (dragOverlay != null) {
      const p = toWorld(e);
      overlayPts[dragOverlay] = {
        x: Math.round(p.x * 10) / 10,
        y: Math.round(p.y * 10) / 10,
      };
      render();
      return;
    }
    if (drag == null) return;
    const p = toWorld(e);
    points[drag] = {
      x: Math.round(p.x * 10) / 10,
      y: Math.round(p.y * 10) / 10,
    };
    render();   // locked 时只改几何，不改 frozen 数值
  });

  const endDrag = () => { drag = null; dragOverlay = null; };
  map.addEventListener('pointerup', endDrag);
  map.addEventListener('pointercancel', endDrag);

  function loadSeq1() {
    mode = 'seq1';
    points = DEFAULT_POINTS.map((p) => ({ ...p }));
    delays = [];
    selected = -1;
    drag = null;
    locked = true;
    frozen = null;
    overlay2 = true;
    overlayPts = [];
    overlayManual = false;
    overlayEl.disabled = false;
    overlayEl.checked = true;
    lockEl.disabled = false;
    lockEl.checked = true;
    render();
  }

  function loadSeq2() {
    mode = 'seq2';
    points = SEQ2_POINTS.map((p) => ({ ...p }));
    delays = SEQ2_STEPS.map((s, i) => i === SEQ2_STEPS.length - 1 ? 0 : 200);
    selected = -1;
    drag = null;
    locked = true;
    frozen = { steps: SEQ2_STEPS.map((s) => ({ ...s })) };
    overlay2 = false;
    overlayPts = [];
    overlayManual = false;
    overlayEl.checked = false;
    overlayEl.disabled = true;
    lockEl.disabled = true;
    lockEl.checked = true;
    render();
  }

  document.getElementById('load1').addEventListener('click', loadSeq1);
  document.getElementById('load2').addEventListener('click', loadSeq2);

  document.getElementById('add').addEventListener('click', () => {
    if (mode === 'seq2') { statusEl.textContent = '连贯2只允许拖图，不改航点数量'; return; }
    const last = points[points.length - 1];
    const prev = points[points.length - 2] || { x: last.x, y: last.y - 1 };
    let hx = last.x - prev.x, hy = last.y - prev.y;
    if (!hx && !hy) { hx = 0; hy = 1; }
    const len = Math.hypot(hx, hy);
    points.push({
      x: Math.round((last.x + hx / len * 20) * 10) / 10,
      y: Math.round((last.y + hy / len * 20) * 10) / 10,
    });
    selected = points.length - 1;
    frozen = null;
    overlayPts = [];
    overlayManual = false;
    render();
  });

  document.getElementById('del').addEventListener('click', () => {
    if (mode === 'seq2') { statusEl.textContent = '连贯2只允许拖图，不改航点数量'; return; }
    if (selected <= 0) { statusEl.textContent = '起点不能删除'; return; }
    points.splice(selected, 1);
    selected = -1;
    frozen = null;
    overlayPts = [];
    overlayManual = false;
    render();
  });

  document.getElementById('reset').addEventListener('click', () => {
    if (mode === 'seq2') { loadSeq2(); return; }
    loadSeq1();
  });

  lockEl.addEventListener('change', () => {
    locked = lockEl.checked;
    frozen = null;
    render();
  });

  overlayEl.addEventListener('change', () => {
    overlay2 = overlayEl.checked;
    if (overlay2) {
      overlayPts = [];
      overlayManual = false;
    }
    render();
  });

  function download(name, text, type = 'text/plain') {
    const blob = new Blob([text], { type });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = name;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 1500);
  }

  document.getElementById('exportSvg').addEventListener('click', () => {
    const text = map.outerHTML.replace('<svg ', '<svg xmlns="http://www.w3.org/2000/svg" ');
    download('route.svg', text, 'image/svg+xml');
  });

  document.getElementById('exportJson').addEventListener('click', () => {
    const data = getData();
    const steps = data.steps.map((s, i) => {
      const label = labelFor(s);
      if (s.type === 'move') {
        const cm = label.startsWith('后退') ? -round(s.cm) : round(s.cm);
        return { type: 'move', cm, delay_ms: delays[i] ?? 0, label };
      }
      return { type: 'turn', deg: round(s.deg), delay_ms: delays[i] ?? 0, label };
    });
    const obj = {
      countsPerMeter: CPM,
      turn90Counts: T90,
      routes: { '自定义': steps },
    };
    download('routes-custom.json', JSON.stringify(obj, null, 2), 'application/json');
  });

  document.getElementById('exportPlan').addEventListener('click', () => {
    const data = getData();
    const lines = ['步骤,动作,计数,延时ms,固件映射'];
    data.steps.forEach((s, i) => {
      const label = labelFor(s);
      const mapCode = s.type === 'move'
        ? `${label.startsWith('后退') ? 'start_distance_fore' : 'start_distance_back'}(${s.counts})`
        : `start_turn(${s.deg > 0 ? 1 : 0})` + (Math.abs(Math.abs(s.deg) - 90) > 0.5 ? `; turn_target=${Math.round(Math.abs(s.deg) / 90 * T90)}` : '');
      lines.push([i + 1, label, s.counts, delays[i] ?? 0, mapCode].join(','));
    });
    const text = lines.join('\n');
    outEl.textContent = text;
    download('route-plan.csv', text, 'text/csv');
  });

  render();
})();
