import { readFileSync, writeFileSync } from 'node:fs';

const dir = 'C:/Users/ikun/Desktop/A/car-code-final';
const cfg = JSON.parse(readFileSync(`${dir}/routes.json`, 'utf8'));
const CPM = cfg.countsPerMeter;
const T90 = cfg.turn90Counts;

const rad = (d) => d * Math.PI / 180;
const n = (v) => Math.round(v);
const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');

function plan(name, steps) {
  let heading = 90; // up
  let x = 0, y = 0;
  const pts = [{ x, y }];
  const segs = [];
  const turns = [];
  const rows = [];

  for (const s of steps) {
    if (s.type === 'move') {
      const x2 = x + s.cm * Math.cos(rad(heading));
      const y2 = y + s.cm * Math.sin(rad(heading));
      const counts = n(Math.abs(s.cm) / 100 * CPM);
      segs.push({ x1: x, y1: y, x2, y2, label: s.label, counts });
      rows.push({ action: s.label, kind: 'move', value_cm: s.cm, counts, delay_ms: s.delay_ms || 0 });
      x = x2; y = y2;
      pts.push({ x, y });
    } else {
      const counts = n(Math.abs(s.deg) / 90 * T90);
      turns.push({ x, y, deg: s.deg, label: s.label, counts });
      rows.push({ action: s.label, kind: 'turn', value_deg: s.deg, counts, delay_ms: s.delay_ms || 0 });
      heading -= s.deg;   /* 航向 90=上；右转为正，屏幕坐标顺时针 */
    }
  }
  return { name, pts, segs, turns, rows, heading };
}

function makeSvg(p) {
  const pad = 52;
  const xs = p.pts.map(q => q.x);
  const ys = p.pts.map(q => q.y);
  const minX = Math.min(...xs) - 12, maxX = Math.max(...xs) + 12;
  const minY = Math.min(...ys) - 12, maxY = Math.max(...ys) + 12;
  const W = 760, H = 700;
  const sx = (maxX - minX) || 1;
  const sy = (maxY - minY) || 1;
  const scale = Math.min((W - pad * 2) / sx, (H - pad * 2 - 70) / sy);
  const X = (x) => pad + (x - minX) * scale;
  const Y = (y) => H - pad - 42 - (y - minY) * scale;

  const lines = [];
  const labels = [];
  for (const s of p.segs) {
    lines.push(`<line x1="${X(s.x1)}" y1="${Y(s.y1)}" x2="${X(s.x2)}" y2="${Y(s.y2)}" class="seg" marker-end="url(#arrow)"/>`);
    const mx = X((s.x1 + s.x2) / 2);
    const my = Y((s.y1 + s.y2) / 2);
    labels.push(`<text x="${mx}" y="${my - 9}" class="segLabel">${esc(s.label)} · ${s.counts}</text>`);
  }
  for (const t of p.turns) {
    const cx = X(t.x), cy = Y(t.y);
    const r = 17;
    const sweep = t.deg > 0 ? 1 : 0;
    lines.push(`<path d="M ${cx - r} ${cy} A ${r} ${r} 0 0 ${sweep} ${cx + r} ${cy}" class="turnArc"/>`);
    labels.push(`<text x="${cx + 22}" y="${cy - 10}" class="turnLabel">${esc(t.label)} · ${t.counts}</text>`);
  }
  const start = p.pts[0], end = p.pts[p.pts.length - 1];
  const grid = [];
  for (let gx = Math.ceil(minX / 10) * 10; gx <= maxX; gx += 10) {
    grid.push(`<line x1="${X(gx)}" y1="${pad}" x2="${X(gx)}" y2="${H - pad - 42}" class="grid"/>`);
    grid.push(`<text x="${X(gx)}" y="${H - pad - 26}" class="axis">${gx}</text>`);
  }
  for (let gy = Math.ceil(minY / 10) * 10; gy <= maxY; gy += 10) {
    grid.push(`<line x1="${pad}" y1="${Y(gy)}" x2="${W - pad}" y2="${Y(gy)}" class="grid"/>`);
    grid.push(`<text x="${pad - 12}" y="${Y(gy) + 4}" class="axis" text-anchor="end">${gy}</text>`);
  }

  const summary = p.rows.map(r => r.kind === 'move'
    ? `${r.action}: ${r.value_cm}cm = ${r.counts} 计数`
    : `${r.action}: ${r.value_deg}° = ${r.counts} 计数`).join('　');

  return `<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">
<defs>
  <marker id="arrow" markerWidth="10" markerHeight="10" refX="8" refY="3" orient="auto" markerUnits="strokeWidth">
    <path d="M0,0 L0,6 L9,3 z" fill="#4de2c0"/>
  </marker>
</defs>
<rect width="100%" height="100%" fill="#0f141a"/>
<text x="28" y="34" class="title">${esc(p.name)} 路线图（单位 cm，航向以向上为 0°）</text>
${grid.join('\n')}
${lines.join('\n')}
<circle cx="${X(start.x)}" cy="${Y(start.y)}" r="7" class="start"/>
<text x="${X(start.x) + 10}" y="${Y(start.y) + 4}" class="startText">起点</text>
<circle cx="${X(end.x)}" cy="${Y(end.y)}" r="7" class="end"/>
<text x="${X(end.x) + 10}" y="${Y(end.y) + 4}" class="endText">终点</text>
${labels.join('\n')}
<rect x="24" y="${H - 32}" width="${W - 48}" height="20" rx="5" fill="#151b22"/>
<text x="34" y="${H - 18}" class="summary">${esc(summary)}</text>
<style>
  .grid { stroke:#25303a; stroke-width:0.7; }
  .axis { fill:#667783; font:9px Consolas,monospace; }
  .seg { stroke:#4de2c0; stroke-width:2.2; fill:none; }
  .turnArc { stroke:#ffcf5a; stroke-width:1.8; fill:none; }
  .segLabel { fill:#b9ffec; font:11px "Microsoft YaHei",sans-serif; text-anchor:middle; }
  .turnLabel { fill:#ffe29a; font:10px "Microsoft YaHei",sans-serif; }
  .title { fill:#eaf7f4; font:bold 16px "Microsoft YaHei",sans-serif; }
  .start { fill:#58e08a; } .end { fill:#ff6b6b; }
  .startText { fill:#8af0b0; font:11px "Microsoft YaHei",sans-serif; }
  .endText { fill:#ff9a9a; font:11px "Microsoft YaHei",sans-serif; }
  .summary { fill:#8fa4b2; font:10px "Microsoft YaHei",sans-serif; }
</style>
</svg>`;
}

const summary = [];
for (const [name, steps] of Object.entries(cfg.routes)) {
  const p = plan(name, steps);
  writeFileSync(`${dir}/route-${name}.svg`, makeSvg(p), 'utf8');
  summary.push(name);
  const rows = p.rows.map(r => [
    name,
    r.action,
    r.kind,
    r.kind === 'move' ? r.value_cm : r.value_deg,
    r.counts,
    r.delay_ms
  ].join(','));
  writeFileSync(`${dir}/route-${name}.csv`, '路线,动作,类型,值,计数,延时ms\n' + rows.join('\n') + '\n', 'utf8');
}
console.log('generated', summary.join(', '));
