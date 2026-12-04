import { readFileSync, writeFileSync } from 'node:fs';

const dir = 'C:/Users/ikun/Desktop/A/car-code-final';
const cfg = JSON.parse(readFileSync(`${dir}/routes.json`, 'utf8'));
const CPM = cfg.countsPerMeter;
const T90 = cfg.turn90Counts;
const rad = (d) => d * Math.PI / 180;
const round = (v) => Number(v.toFixed(1));

function simulate(steps, startX = 0, startY = 0, startHeading = 90) {
  let x = startX, y = startY, heading = startHeading;
  const pts = [{ x, y }];
  const segs = [], turns = [];
  for (const s of steps) {
    if (s.type === 'move') {
      const x2 = x + s.cm * Math.cos(rad(heading));
      const y2 = y + s.cm * Math.sin(rad(heading));
      segs.push({ x1: x, y1: y, x2, y2, label: s.label, cm: s.cm, counts: Math.round(Math.abs(s.cm) / 100 * CPM) });
      x = x2; y = y2; pts.push({ x, y });
    } else {
      turns.push({ x, y, deg: s.deg, label: s.label, counts: Math.round(Math.abs(s.deg) / 90 * T90) });
      heading -= s.deg;
    }
  }
  return { pts, segs, turns, heading, end: { x, y } };
}

const r1 = simulate(cfg.routes['连贯1']);
const r2 = simulate(cfg.routes['连贯2'], r1.end.x, r1.end.y, r1.heading);

const all = [...r1.pts, ...r2.pts];
const xs = all.map(p => p.x), ys = all.map(p => p.y);
const minX = Math.min(...xs) - 15, maxX = Math.max(...xs) + 15;
const minY = Math.min(...ys) - 15, maxY = Math.max(...ys) + 15;
const W = 980, H = 760, pad = 70;
const scale = Math.min((W - pad * 2) / (maxX - minX), (H - pad * 2 - 80) / (maxY - minY));
const X = x => pad + (x - minX) * scale;
const Y = y => H - pad - 55 - (y - minY) * scale;

const grid = [];
for (let gx = Math.ceil(minX / 20) * 20; gx <= maxX; gx += 20) {
  grid.push(`<line x1="${X(gx)}" y1="${pad}" x2="${X(gx)}" y2="${H - pad - 55}" class="g"/>`);
  grid.push(`<text x="${X(gx)}" y="${H - pad - 40}" class="ax">${gx}</text>`);
}
for (let gy = Math.ceil(minY / 20) * 20; gy <= maxY; gy += 20) {
  grid.push(`<line x1="${pad}" y1="${Y(gy)}" x2="${W - pad}" y2="${Y(gy)}" class="g"/>`);
  grid.push(`<text x="${pad - 12}" y="${Y(gy) + 3}" class="ax" text-anchor="end">${gy}</text>`);
}

function drawRoute(r, css, labelDy, marker) {
  const out = [];
  for (const s of r.segs) {
    out.push(`<line x1="${X(s.x1)}" y1="${Y(s.y1)}" x2="${X(s.x2)}" y2="${Y(s.y2)}" class="${css}" marker-end="url(#${marker})"/>`);
    const mx = X((s.x1 + s.x2) / 2), my = Y((s.y1 + s.y2) / 2);
    out.push(`<text x="${mx}" y="${my + labelDy}" class="lbl ${css}l">${s.label}</text>`);
  }
  for (const t of r.turns) {
    if (Math.abs(t.deg) < 0.1) continue;
    out.push(`<text x="${X(t.x) + 8}" y="${Y(t.y) - 8}" class="turn ${css}t">${t.label}</text>`);
  }
  return out.join('');
}

const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">
<defs>
  <marker id="a1" markerWidth="10" markerHeight="10" refX="8" refY="3" orient="auto" markerUnits="strokeWidth"><path d="M0,0 L0,6 L9,3 z" fill="#4de2c0"/></marker>
  <marker id="a2" markerWidth="10" markerHeight="10" refX="8" refY="3" orient="auto" markerUnits="strokeWidth"><path d="M0,0 L0,6 L9,3 z" fill="#ff5c5c"/></marker>
</defs>
<rect width="100%" height="100%" fill="#0f141a"/>
<text x="28" y="34" class="title">连贯1 + 连贯2 叠加路线（红线从连贯1终点开始）</text>
<text x="28" y="54" class="sub">青线：连贯1　红线：连贯2　单位 cm　航向以上为 90°</text>
${grid.join('\n')}
${drawRoute(r1, 's1', -9, 'a1')}
${drawRoute(r2, 's2', 15, 'a2')}
<circle cx="${X(0)}" cy="${Y(0)}" r="7" fill="#58e08a"/>
<text x="${X(0) + 10}" y="${Y(0) + 4}" class="mark" fill="#8af0b0">起点</text>
<circle cx="${X(r1.end.x)}" cy="${Y(r1.end.y)}" r="7" fill="#ffcf5a"/>
<text x="${X(r1.end.x) + 10}" y="${Y(r1.end.y) + 4}" class="mark" fill="#ffe29a">连贯1终点 / 连贯2起点</text>
<circle cx="${X(r2.end.x)}" cy="${Y(r2.end.y)}" r="7" fill="#ff5c5c"/>
<text x="${X(r2.end.x) + 10}" y="${Y(r2.end.y) + 4}" class="mark" fill="#ff9a9a">连贯2终点</text>
<style>
  .g{stroke:#26333d;stroke-width:1}
  .ax{fill:#5e7481;font:9px Consolas,monospace;text-anchor:middle}
  .s1{stroke:#4de2c0;stroke-width:2.2;fill:none}
  .s2{stroke:#ff5c5c;stroke-width:2.8;fill:none}
  .lbl{font:10px "Microsoft YaHei",sans-serif;text-anchor:middle}
  .s1l{fill:#8ff5da}
  .s2l{fill:#ff8d8d}
  .turn{font:10px "Microsoft YaHei",sans-serif}
  .s1t{fill:#ffdf8d}
  .s2t{fill:#ffb0b0}
  .title{fill:#eaf7f4;font:bold 17px "Microsoft YaHei",sans-serif}
  .sub{fill:#8fa4b2;font:11px "Microsoft YaHei",sans-serif}
  .mark{font:11px "Microsoft YaHei",sans-serif}
</style>
</svg>`;

writeFileSync(`${dir}/route-combined.svg`, svg, 'utf8');
console.log('combined written');
