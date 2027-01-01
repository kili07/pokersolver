// Diagramme als SVG, mit Fadenkreuz und Hinweis. Sie füllen die Fläche, in der sie stehen.
import { h, svg, num } from './lib.js';
import { tipAt, tipOff } from './tipp.js';

function ticks(lo, hi, n = 5) {
  const span = hi - lo || 1, raw = span / n, p = 10 ** Math.floor(Math.log10(raw)), step = [1, 2, 2.5, 5, 10].map(x => x * p).find(x => x >= raw);
  const out = []; for (let v = Math.ceil(lo / step - 1e-9) * step; v <= hi + step * 1e-6; v += step) out.push(Math.abs(v) < step * 1e-6 ? 0 : v);
  return { list: out, digits: step < 1 ? (step < 0.1 ? 2 : 1) : 0 };
}

// series: [{name, color, points: [[x, y]], area}], fx/fy: Text für x und y
export function lineChart({ series, fx = v => num(v, 0), fy = v => num(v, 0), xmin, xmax, ymin, ymax, title, step, xticks, unit = '', digits = 1 }) {
  const all = series.flatMap(s => s.points), xs = all.map(p => p[0]), ys = all.map(p => p[1]);
  const x0 = xmin ?? Math.min(...xs), x1 = xmax ?? Math.max(...xs); let y0 = ymin ?? Math.min(0, ...ys), y1 = ymax ?? Math.max(0, ...ys); if (y0 === y1) y1 = y0 + 1;
  if (ymin === undefined && y0 < 0) y0 -= (y1 - y0) * 0.04; if (ymax === undefined) y1 += (y1 - y0) * 0.04;
  const box = h('div', { cls: 'diagramm', role: 'group', 'aria-label': title });
  const draw = () => {
    const W = Math.max(240, box.clientWidth || 640), H = Math.max(90, box.clientHeight || 260), yt = ticks(y0, y1, Math.max(2, Math.round(H / 62))), L = 14 + Math.max(...yt.list.map(v => fy(v, yt.digits).length)) * 7.4, R = 12, T = 8, B = 26;
    const X = v => L + (v - x0) / (x1 - x0 || 1) * (W - L - R), Y = v => T + (y1 - v) / (y1 - y0) * (H - T - B);
    const xt = xticks || ticks(x0, x1, Math.max(3, Math.round(W / 130))).list;
    const g = svg('svg', { cls: 'bild', viewBox: `0 0 ${W} ${H}`, tabindex: 0, role: 'img', 'aria-label': `${title || 'Diagramm'}. Mit den Pfeiltasten die Werte ablesen.` },
      yt.list.map(v => [svg('line', { cls: v === 0 ? 'null' : 'gitter', x1: L, x2: W - R, y1: Y(v), y2: Y(v) }), svg('text', { x: L - 9, y: Y(v) + 4, 'text-anchor': 'end' }, fy(v, yt.digits))]),
      xt.map(v => svg('text', { x: Math.min(W - R - 8, Math.max(L + 4, X(v))), y: H - 6, 'text-anchor': 'middle' }, fx(v))),
      series.map(s => {
        let d = ''; s.points.forEach((p, i) => { d += i === 0 ? `M${X(p[0]).toFixed(1)} ${Y(p[1]).toFixed(1)}` : step ? `H${X(p[0]).toFixed(1)}V${Y(p[1]).toFixed(1)}` : `L${X(p[0]).toFixed(1)} ${Y(p[1]).toFixed(1)}`; });
        return [s.area && s.points.length ? svg('path', { d: `${d}L${X(s.points.at(-1)[0])} ${Y(0)}L${X(s.points[0][0])} ${Y(0)}Z`, fill: `var(--${s.color})`, 'fill-opacity': 0.1 }) : null, svg('path', { cls: 'kurve', d, stroke: `var(--${s.color})` })];
      }));
    const line = svg('line', { cls: 'faden', y1: T, y2: H - B, visibility: 'hidden' }), dots = series.map(s => svg('circle', { r: 4.5, fill: `var(--${s.color})`, stroke: 'var(--flaeche)', 'stroke-width': 2, visibility: 'hidden' }));
    g.append(line, ...dots);
    const base = series.reduce((a, s) => s.points.length > a.length ? s.points : a, []); let at = base.length - 1;
    const show = i => {
      at = Math.max(0, Math.min(base.length - 1, i)); const x = base[at][0], px = X(x), rows = [];
      line.setAttribute('x1', px); line.setAttribute('x2', px); line.setAttribute('visibility', 'visible');
      series.forEach((s, k) => { let p = s.points[0]; for (const q of s.points) if (Math.abs(q[0] - x) <= Math.abs(p[0] - x)) p = q; if (!p) return; dots[k].setAttribute('cx', X(p[0])); dots[k].setAttribute('cy', Y(p[1])); dots[k].setAttribute('visibility', 'visible'); rows.push(h('tr', h('td', h('i', { cls: 'strichreihe', style: { '--a': `var(--${s.color})` } })), h('td', s.name), h('td', { cls: 'r' }, h('b', fy(p[1], digits) + unit)))); });
      const r = g.getBoundingClientRect(), sx = r.left + px * r.width / W; tipAt({ getBoundingClientRect: () => new DOMRect(sx - 6, r.top + r.height * 0.3, 12, 40) }, [h('h3', fx(x, true)), h('table', h('tbody', rows))], 'seite');
    };
    const hide = () => { tipOff(); line.setAttribute('visibility', 'hidden'); dots.forEach(d => d.setAttribute('visibility', 'hidden')); };
    g.addEventListener('pointermove', e => { const r = g.getBoundingClientRect(), v = x0 + ((e.clientX - r.left) / r.width * W - L) / (W - L - R) * (x1 - x0); let b = 0; base.forEach((p, i) => { if (Math.abs(p[0] - v) < Math.abs(base[b][0] - v)) b = i; }); show(b); });
    g.addEventListener('pointerleave', hide); g.addEventListener('blur', hide);
    g.addEventListener('keydown', e => { const d = { ArrowLeft: -1, ArrowRight: 1, PageUp: -20, PageDown: 20 }[e.key]; if (d) { e.preventDefault(); show(at + d); } });
    box.replaceChildren(g);
  };
  let w = 0, t = 0; new ResizeObserver(() => { if (Math.abs(box.clientWidth - w) > 3 || Math.abs(box.clientHeight - t) > 3) { w = box.clientWidth; t = box.clientHeight; draw(); } }).observe(box);
  return box;
}
export const legend = series => h('div', { cls: 'legende' }, series.map(s => h('span', { title: s.tip }, h('i', { cls: 'strichreihe', style: { '--a': `var(--${s.color})` } }), s.name)));

// Zwei waagerechte Balken je Zeile, zum Vergleichen (du gegen Solver). rows: [{name, a, b, tip}]
export function pairBars(rows, { a, b, fmt }) {
  const max = Math.max(...rows.flatMap(r => [r.a, r.b]), 1e-9), bar = (v, color, name) => [h('span', { cls: 'klein leise' }, name), h('div', { cls: 'strich', style: { '--a': color, width: Math.max(0.4, 100 * v / max) + '%' } }), h('b', { cls: 'zahl r' }, fmt(v))];
  return h('div', { cls: 'stapel' }, rows.map(r => h('div', { cls: 'stapel dicht', title: r.tip }, h('h3', r.name), h('div', { cls: 'vergleich' }, bar(r.a, 'var(--messing)', a), bar(r.b, 'var(--tinte2)', b)))));
}
