// Die 13x13-Matrix: ansehen (Strategie, EV, Equity) und bearbeiten (Ranges).
import { h, clear, num, pct, button, post, get, debounce, fail, askText, ask, toast, choice, slider, klappe, copyText, icon, loading } from './lib.js';
import { COMBO, className, classCount, comboCards, cardNo, card, cards, dot, mixBar, actionName, RANKS } from './cards.js';
import { tipAt, tipOff } from './tipp.js';

// draw(f): f(k) liefert {parts: [[farbe, anteil]], h: 0..1, sub, heat: 0..1 (0,5 = Mitte), mark: 'daneben' oder 'blass'}
// tip(k): Inhalt für den Hinweis an der Maus. small: Vorschau ohne Schrift.
export function matrix({ label = 'Startklassen', pick, hover, tip, small, own = -1 } = {}) {
  const cells = []; let cur = 0, chosen = -1, spot = -1, last = null, info = () => '';
  const el = h('div', { cls: `matrix${pick ? ' auswahl' : ''}${small ? ' klein' : ''}`, role: small ? 'img' : 'application', tabindex: small ? undefined : 0, 'aria-label': small ? label : `${label}. Mit den Pfeiltasten bewegen, mit Enter auswählen.` });
  const say = h('span', { cls: 'nur-vorlesen', 'aria-live': 'polite' });
  for (let k = 0; k < 169; k++) { const s = h('span'), z = h('div', { cls: 'zelle', 'data-k': k }, h('b', className(k)), s); cells.push({ z, s }); el.append(z); }
  const at = e => { const z = e.target.closest?.('.zelle'); return z ? +z.dataset.k : -1; };
  const over = k => { hover?.(k); if (!tip || el.dataset.malt) return; const c = k >= 0 ? tip(k) : null; if (c) tipAt(cells[k].z, c, 'seite'); else tipOff(); };
  const mark = k => cells.forEach((c, i) => c.z.classList.toggle('gewaehlt', i === k));
  if (!small) {
    el.addEventListener('click', e => { const k = at(e); if (k >= 0 && pick) { cur = k; pick(k); } });
    el.addEventListener('pointerover', e => { const k = at(e); if (k >= 0) over(k); });
    el.addEventListener('pointerleave', () => over(-1));
    el.addEventListener('blur', () => { if (tip) tipOff(); });
    el.addEventListener('keydown', e => {
      const d = { ArrowUp: -13, ArrowDown: 13, ArrowLeft: -1, ArrowRight: 1 }[e.key];
      if (d) { const n = cur + d; if (n >= 0 && n < 169 && !(d === -1 && cur % 13 === 0) && !(d === 1 && cur % 13 === 12)) { cur = n; mark(cur); over(cur); say.textContent = className(cur) + ' ' + info(cur); } e.preventDefault(); }
      else if ((e.key === 'Enter' || e.key === ' ') && pick) { e.preventDefault(); pick(cur); }
    });
  }
  const api = {
    el: small ? el : h('div', { cls: 'matrixplatz' }, el, say), grid: el,
    draw(f, describe) {
      last = f; if (describe) info = describe;
      cells.forEach(({ z, s }, k) => {
        const c = f(k) || {}, st = z.style; let cls = 'zelle'; s.removeAttribute('style');
        s.textContent = c.sub ?? '';
        if (c.heat !== undefined && c.heat !== null) {
          const t = Math.max(0, Math.min(1, c.heat)), p = Math.round(Math.abs(t - 0.5) * 200), v = t > 0.5 ? 'gut' : 'schlecht';
          st.backgroundImage = ''; st.backgroundColor = `color-mix(in oklab, var(--mitte), var(--${v}) ${p}%)`; st.setProperty('--schein', st.backgroundColor); st.color = p > 55 ? `var(--auf-${t > 0.5 ? 'call' : 'r2'})` : ''; cls += ' mit';
        } else if (c.parts?.length && (c.h ?? 1) > 0.004) {
          let x = 0, big = null, most = 0; const full = c.h ?? 1, g = [];
          c.parts.forEach((p, i) => { if (!(p[1] > 0.001)) return; const a = x; x += p[1]; const under = Math.min(x, 0.62) - Math.max(a, 0.03); if (under > most) { most = under; big = p[0]; } const col = spot >= 0 && spot !== i ? `color-mix(in oklab, var(--${p[0]}) 17%, var(--leer))` : `var(--${p[0]})`; g.push(`${col} ${(100 * a).toFixed(1)}% ${(100 * x).toFixed(1)}%`); });
          const dim = spot >= 0 && c.parts[spot]?.[0] !== big; big ||= c.parts[0][0];
          st.backgroundColor = ''; st.backgroundImage = `linear-gradient(90deg, ${g.join(', ')})`; st.backgroundSize = `100% ${Math.max(5, Math.round(100 * full))}%`;
          if (full > 0.84 && !dim) { st.color = `var(--auf-${big})`; st.setProperty('--schein', `var(--${big})`); } else { st.color = ''; st.setProperty('--schein', 'var(--leer)'); } cls += ' mit';
          // Die Zahl steht unten rechts, also auf der Farbe, die dort liegt
          let right = big; c.parts.forEach(p => { if (p[1] > 0.14) right = p[0]; }); const on = full > 0.36 && !(spot >= 0 && c.parts[spot]?.[0] !== right); s.style.color = on ? `var(--auf-${right})` : 'var(--tinte)'; s.style.setProperty('--schein', on ? `var(--${right})` : 'var(--leer)');
        } else { st.backgroundImage = ''; st.backgroundColor = ''; st.color = ''; cls += ' aus'; }
        z.className = cls + (k === chosen ? ' gewaehlt' : '') + (k === own ? ' eigene' : '') + (c.mark ? ' ' + c.mark : '');
      });
    },
    spot(i) { if (i === spot) return; spot = i; if (last) api.draw(last); },
    select(k) { chosen = k; mark(k); if (k >= 0) cur = k; },
    get chosen() { return chosen; }, set own(k) { own = k; },
  };
  return api;
}

// Aus Listen je Kombination werden Werte je Startklasse
// p: {c, w, s, e, v, q}; Gewicht je Kombination ist w
export function byClass(p) {
  const A = p.s?.length || 0, out = Array.from({ length: 169 }, () => null);
  p.c.forEach((c, i) => {
    const k = COMBO.cls[c], z = out[k] ||= { w: 0, n: 0, s: Array(A).fill(0), e: Array(A).fill(0), v: 0, vq: 0, q: 0, m: 0, list: [] }, w = p.w[i];
    z.w += w; z.n++; z.list.push(i);
    for (let a = 0; a < A; a++) { z.s[a] += w * p.s[a][i]; if (p.e?.[a]?.[i] !== null && p.e?.[a]) z.e[a] += w * p.e[a][i]; }
    if (p.v && p.v[i] !== null) { z.v += w * p.v[i]; z.m += w; }
    if (p.q && p.q[i] !== null) { z.q += w * p.q[i]; z.vq += w; }
  });
  for (let k = 0; k < 169; k++) { const z = out[k]; if (!z || z.w <= 0) continue; z.s = z.s.map(x => x / z.w); z.e = z.e.map(x => x / z.w); z.v = z.m ? z.v / z.m : null; z.q = z.vq ? z.q / z.vq : null; z.full = z.w / classCount(k); }
  return out;
}

const short = (a, pot) => a.kind === 'bet' || a.kind === 'raise' ? (a.allin ? 'All-in' : (a.kind === 'bet' ? 'Bet ' : 'Raise ') + (a.kind === 'bet' && pot ? num(100 * a.to / pot, 0) + ' %' : num(a.to, 1, 0))) : actionName(a);
export { short as shortAction };
// Alle Kombinationen einer Klasse mit Strategie und EV je Aktion
export function comboCells(p, list, actions, colors, pot) {
  return h('div', { cls: 'kombis' }, [...list].sort((a, b) => p.w[b] - p.w[a]).map(i => {
    const best = p.e ? Math.max(...p.e.map(e => e[i] ?? -1e9)) : 0, names = actions.map(a => short(a, pot));
    return h('div', { cls: 'kombi' },
      h('div', { cls: 'oben' }, h('span', { cls: 'karten' }, comboCards(p.c[i]).map(c => card(c))), h('span', { cls: 'leise', title: p.q && p.q[i] !== null ? `Equity ${pct(p.q[i], 1)}, noch zu ${pct(p.w[i])} in der Range` : undefined }, p.q && p.q[i] !== null ? pct(p.q[i]) : pct(p.w[i]))),
      p.s?.length ? mixBar(p.s.map(s => s[i]), colors, false, names) : null,
      p.s?.length && p.e ? h('dl', actions.flatMap((a, k) => [h('dt', dot(colors[k]), names[k]), h('dd', pct(p.s[k][i])), h('dd', p.e[k][i] === null ? '' : p.e[k][i] >= best - 0.005 ? h('b', num(p.e[k][i], 2)) : num(p.e[k][i], 2))])) : p.v ? h('span', { cls: 'zahl' }, 'EV ', num(p.v[i], 2), ' bb') : null);
  }));
}
// Dieselben Zahlen kurz als Hinweis an der Maus
export function strategyTip(k, z, actions, colors, pot, extra) {
  if (!z || !(z.w > 0)) return [h('h3', className(k)), 'nicht in der Range'];
  const best = z.e?.length ? Math.max(...z.e) : 0;
  return [h('h3', className(k)), z.s?.length ? h('table', h('tbody', actions.map((a, i) => h('tr', h('td', dot(colors[i]), ' ', short(a, pot)), h('td', { cls: 'r' }, pct(z.s[i])), z.e?.length ? h('td', { cls: 'r' }, z.e[i] >= best - 0.005 ? h('b', num(z.e[i], 2)) : num(z.e[i], 2)) : null)))) : `zu ${pct(z.full)} in der Range`, extra ? h('div', extra) : null];
}

export const heatLegend = (left, right) => h('div', { cls: 'legende' }, h('span', left, h('i', { cls: 'skala', style: { background: 'linear-gradient(90deg, var(--schlecht), var(--mitte), var(--gut))' } }), right));

// ---- Ranges bearbeiten ----------------------------------------------------------
let orderCache = null;
export const strength = async () => orderCache ||= await get('range/order');
const INDEX = Array.from({ length: 169 }, () => []); COMBO.cls.forEach((k, i) => INDEX[k].push(i));
export const classWeights = w => INDEX.map(l => l.reduce((s, i) => s + w[i], 0) / l.length);
export const fromClasses = cls => { const w = Array(1326); COMBO.cls.forEach((k, i) => { w[i] = cls[k]; }); return w; };

// Kleine Vorschau einer Range, paint(k) darf eigene Farben liefern
export function rangePreview(cls, label = 'Range', paint) {
  const m = matrix({ small: true, label }); m.draw(paint || (k => ({ parts: cls[k] > 0 ? [['call', 1]] : [], h: cls[k] }))); return m.el;
}
export async function rangeLibrary(kind = 'range') { return (await get('items', { kind })).map(x => ({ name: x.name, text: x.data })); }

const sorted = k => { const r = Math.floor(k / 13), c = k % 13; return [Math.min(r, c), Math.max(r, c)]; }, suited = k => k % 13 > Math.floor(k / 13), pair = k => k % 14 === 0;
const GROUPS = [['Alle Paare', pair], ['Asse suited', k => suited(k) && sorted(k)[0] === 0], ['Könige suited', k => suited(k) && sorted(k)[0] === 1], ['Broadways suited', k => suited(k) && sorted(k)[1] < 5], ['Broadways offsuit', k => !suited(k) && !pair(k) && sorted(k)[1] < 5], ['Suited Connectors', k => suited(k) && sorted(k)[1] - sorted(k)[0] === 1], ['Suited Gapper', k => suited(k) && sorted(k)[1] - sorted(k)[0] === 2], ['Asse offsuit', k => !suited(k) && !pair(k) && sorted(k)[0] === 0]];

// Mit gedrückter Maus über die Matrix malen. start(k) beim ersten Feld, over(k) für jedes Feld, end() beim Loslassen.
export function paintable(m, start, over, end) {
  let on = false; const cellAt = e => { const z = document.elementFromPoint(e.clientX, e.clientY)?.closest?.('.zelle'); return z && m.grid.contains(z) ? +z.dataset.k : -1; };
  m.grid.classList.add('malen');
  m.grid.addEventListener('pointerdown', e => { const k = cellAt(e); if (k < 0 || e.button || start(k) === false) return; on = true; m.grid.dataset.malt = 1; tipOff(); m.grid.setPointerCapture(e.pointerId); over(k); });
  m.grid.addEventListener('pointermove', e => { if (on) { const k = cellAt(e); if (k >= 0) over(k); } });
  const stop = () => { if (on) { on = false; delete m.grid.dataset.malt; end(); } };
  m.grid.addEventListener('pointerup', stop); m.grid.addEventListener('pointercancel', stop);
  return cellAt;
}

// Große Matrix zum Malen mit Werkzeugen. onchange(text, klassen) nach jeder Änderung.
export function rangeEditor(text, onchange, { title = 'Range', extra, color = 'call' } = {}) {
  let w = Array(1326).fill(0), cls = Array(169).fill(0), suits = false, brush = 1, steps = [], combos = 0;
  const line = h('input', { type: 'text', spellcheck: 'false', 'aria-label': title + ' als Text', placeholder: 'z. B. 22+, A2s+, KTo+, 76s:0.5' }), info = h('span', { cls: 'zahl leise', 'aria-live': 'polite' });
  const name = h('h2', title), m = matrix({ label: title, pick: () => {}, tip: k => [h('h3', className(k)), cls[k] > 0 ? `${num(100 * cls[k], 0)} %, ${num(cls[k] * classCount(k), 1, 0)} von ${classCount(k)} Kombinationen` : 'nicht in der Range', suits && INDEX[k].some(i => Math.abs(w[i] - cls[k]) > 0.004) ? h('div', INDEX[k].filter(i => w[i] > 0).map(i => [cards(comboCards(i)), ' '])) : null, h('div', { cls: 'zart' }, 'Rechtsklick: einzelne Farben')] });
  const refresh = () => { cls = classWeights(w); suits = INDEX.some((l, k) => l.some(i => Math.abs(w[i] - cls[k]) > 0.004)); combos = w.reduce((a, b) => a + b, 0); info.textContent = `${num(100 * combos / 1326, 1)} %, ${num(combos, 1, 0)} Kombinationen`; const most = suits ? Math.max(0.02, ...cls) : 1; m.draw(k => ({ parts: cls[k] > 0 ? [[color, 1]] : [], h: cls[k] / most, sub: cls[k] > 0 && cls[k] < 0.995 ? num(100 * cls[k], 0) : '' }), k => num(100 * cls[k], 0) + ' %'); back.disabled = !steps.length; };
  const keep = () => { steps.push([...w]); if (steps.length > 60) steps.shift(); };
  const send = debounce(async () => { try { const r = await post('range/format', suits ? { w: w.map(x => Math.round(x * 1000) / 1000) } : { cls }); text = line.value = r.text; line.removeAttribute('aria-invalid'); line.removeAttribute('data-tip'); onchange(text, cls); } catch (e) { fail(e); } }, 120);
  const parse = debounce(async quiet => { try { const r = await post('range/parse', { text: line.value }); w = r.w || fromClasses(r.cls); line.removeAttribute('aria-invalid'); line.removeAttribute('data-tip'); text = line.value; refresh(); if (quiet !== true) onchange(text, cls); } catch (e) { line.setAttribute('aria-invalid', 'true'); line.dataset.tip = e.message; } }, 180);
  const fill = (k, v) => INDEX[k].forEach(i => { w[i] = v; });
  const change = f => { keep(); f(); refresh(); send(); };

  // Malen: der erste Klick entscheidet, ob gesetzt oder gelöscht wird
  let to = 0; const cellAt = paintable(m, k => { keep(); to = Math.abs(cls[k] - brush) < 0.001 ? 0 : brush; }, k => { if (Math.abs(cls[k] - to) > 0.001) { fill(k, to); refresh(); } }, () => { refresh(); send(); });
  m.grid.addEventListener('keydown', e => { if (e.key === 'Enter' || e.key === ' ') { const k = m.grid.querySelector('.gewaehlt')?.dataset.k; if (k !== undefined) change(() => fill(+k, Math.abs(cls[k] - brush) < 0.001 ? 0 : brush)); } else if ((e.ctrlKey || e.metaKey) && e.key === 'z') undo(); });
  m.grid.addEventListener('contextmenu', e => { const k = cellAt(e); if (k >= 0) { e.preventDefault(); suitMenu(m.grid.children[k], k); } });
  line.addEventListener('input', () => { if (!steps.length || steps.at(-1).some((x, i) => x !== w[i])) keep(); parse(); });
  const undo = () => { if (!steps.length) return; w = steps.pop(); refresh(); send(); };

  // Einzelne Farben einer Hand
  function suitMenu(anchor, k) {
    const box = h('div', { cls: 'farbenwahl' }), draw = () => clear(box, INDEX[k].map(i => h('button', { type: 'button', 'aria-pressed': String(w[i] > 0), onclick: () => { change(() => { w[i] = Math.abs(w[i] - brush) < 0.001 ? 0 : brush; }); draw(); } }, cards(comboCards(i)), `${num(100 * w[i], 0)} %`)));
    draw(); klappe(anchor, h('div', { cls: 'stapel dicht' }, h('h3', `${className(k)}, einzelne Farben`), box, h('div', { cls: 'knopfreihe' }, button('Alle', () => { change(() => fill(k, brush)); draw(); }, { cls: 'klein' }), button('Keine', () => { change(() => fill(k, 0)); draw(); }, { cls: 'klein' }))));
  }
  const set = (t, quiet) => { if (line.value && line.value !== t) keep(); line.value = t; parse(quiet); };
  const load = e => { const b = e.currentTarget, box = h('div', { cls: 'stapel dicht', style: { 'min-width': '15rem' } }, loading()), p = klappe(b, box); rangeLibrary().then(l => { const list = () => { clear(box, h('h3', 'Gespeicherte Ranges'), l.length ? l.map(x => h('div', { cls: 'leiste' }, h('button', { type: 'button', cls: 'knopf still klein dehnbar', style: { 'justify-content': 'start' }, onclick: () => { set(x.text); p.close(); } }, x.name), button('', async () => { await post('items/delete', { kind: 'range', name: x.name }); l = l.filter(y => y !== x); list(); }, { icon: 'trash-2', cls: 'still klein nur-icon', label: x.name + ' löschen' }))) : h('p', { cls: 'leise' }, 'Noch keine gespeichert.'), h('div', { cls: 'trenn knopfreihe' }, button('Diese Range speichern', async () => { p.close(); const n = await askText('Range speichern', 'Name', title === 'Range' ? '' : name.textContent); if (n) { await post('items/save', { kind: 'range', name: n, data: line.value }); toast('Range gespeichert'); } }, { cls: 'klein', icon: 'save' }), button('Als Text kopieren', () => { copyText(line.value); p.close(); }, { cls: 'klein', icon: 'copy' }))); p.place(); }; list(); }).catch(fail); };
  const groups = e => { const p = klappe(e.currentTarget, h('div', { cls: 'stapel dicht' }, h('h3', `Gruppen mit ${num(100 * brush, 0)} % einfügen`), h('div', { cls: 'felder', style: { gap: '.3rem', width: '24rem', 'max-width': '80vw', 'grid-template-columns': '1fr 1fr' } }, GROUPS.map(([t, f]) => button(t, () => change(() => { for (let k = 0; k < 169; k++) if (f(k)) fill(k, brush); }), { cls: 'klein', })), button('Alle Hände', () => change(() => w.fill(brush)), { cls: 'klein' })), h('p', { cls: 'klein leise' }, 'Ein Rechtsklick auf ein Feld öffnet die einzelnen Farben einer Hand.'))); };
  const back = button('', undo, { icon: 'undo-2', cls: 'still klein nur-icon', label: 'Rückgängig', disabled: true }), topText = h('span', { cls: 'zahl', style: { width: '3.1rem' } }, 'Beste');
  const top = slider(0, async v => { const o = await strength(); let left = 13.26 * v; if (!top.moved) { keep(); top.moved = true; } w.fill(0); for (const k of o) { if (left <= 0) break; fill(k, Math.min(1, Math.round(100 * left / classCount(k)) / 100)); left -= classCount(k); } topText.textContent = num(v, 0) + ' %'; refresh(); send(); }, { 'aria-label': 'Beste Hände in Prozent', title: 'Die besten x Prozent aller Hände' }); top.addEventListener('change', () => { top.moved = false; });
  const el = h('div', { cls: 'editor' }, h('div', { cls: 'titelzeile' }, name, h('span', { cls: 'rechts' }, info, extra)), m.el,
    h('div', { cls: 'werkzeug' }, choice([[1, '100', 'Malen mit vollem Gewicht'], [0.75, '75'], [0.5, '50'], [0.25, '25', 'Ein Viertel der Zeit dabei']], 1, v => { brush = v; }, 'Gewicht beim Malen in Prozent'), h('label', { cls: 'schieber' }, topText, top), back, button('', groups, { icon: 'layers', cls: 'still klein nur-icon', label: 'Gruppen einfügen' }), button('', load, { icon: 'folder-open', cls: 'still klein nur-icon', label: 'Laden und speichern' }), button('', () => change(() => w.fill(0)), { icon: 'eraser', cls: 'still klein nur-icon', label: 'Leeren' })), line);
  line.value = text || ''; refresh(); if (text) parse(true);
  return { el, set, title(t) { name.textContent = t; }, get text() { return text; }, get cls() { return cls; }, get combos() { return combos; } };
}
