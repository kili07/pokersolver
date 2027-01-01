// Bausteine für alle Seiten: Elemente bauen, Server fragen, Zahlen schreiben.
import { ICONS } from './icons.js';

function put(el, kids) {
  for (const k of kids) {
    if (k === null || k === undefined || k === false) continue;
    if (Array.isArray(k)) put(el, k); else el.append(k instanceof Node ? k : document.createTextNode(String(k).replace(/(\d) (?=(?:bb|%|MB|GB)(?!\w))/g, '$1\u00a0'))); // Zahl und Einheit bleiben in einer Zeile
  }
  return el;
}
function setProps(el, props) {
  for (const [k, v] of Object.entries(props || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
    else if (k === 'title') el.dataset.tip = v; // eigener Hinweis statt dem des Browsers, siehe tipp.js
    else if (k === 'style') for (const [p, x] of Object.entries(v)) el.style.setProperty(p, x);
    else if (k === 'value' || k === 'checked' || k === 'selected' || k === 'indeterminate') el[k] = v;
    else el.setAttribute(k === 'cls' ? 'class' : k, v === true ? '' : v);
  }
  return el;
}
// Text wird immer als Text eingefügt, nie als HTML
export const h = (tag, props, ...kids) => { const p = props && !(props instanceof Node) && typeof props === 'object' && !Array.isArray(props) ? props : null; const el = document.createElement(tag); if (p?.value !== undefined && tag === 'select') { put(el, kids); return setProps(el, p); } return put(setProps(el, p), p ? kids : [props, ...kids]); };
export const svg = (tag, props, ...kids) => put(setProps(document.createElementNS('http://www.w3.org/2000/svg', tag), props), kids);
export function icon(name, label) {
  const t = document.createElement('template');
  t.innerHTML = `<svg class="icon" viewBox="0 0 24 24" aria-hidden="true">${ICONS[name] || ''}</svg>`; // nur eigene, feste Zeichen
  const el = t.content.firstChild;
  if (label) { el.removeAttribute('aria-hidden'); el.setAttribute('role', 'img'); el.setAttribute('aria-label', label); }
  return el;
}
export const clear = (el, ...kids) => { el.replaceChildren(); return put(el, kids); };
export const button = (text, onclick, opt = {}) => {
  const b = h('button', { type: 'button', cls: 'knopf ' + (opt.cls || ''), title: opt.title || (text === '' ? opt.label : undefined), 'aria-label': opt.label || (text === '' ? opt.title : undefined), disabled: opt.disabled, 'aria-pressed': opt.pressed === undefined ? undefined : String(opt.pressed) }, opt.icon && icon(opt.icon), text);
  b.addEventListener('click', async e => {
    if (b.dataset.busy) return;
    const r = onclick(e);
    if (r instanceof Promise) { b.dataset.busy = 1; b.setAttribute('aria-busy', 'true'); try { await r; } catch (x) { fail(x); } finally { delete b.dataset.busy; b.removeAttribute('aria-busy'); } }
  });
  return b;
};

// ---- Server --------------------------------------------------------------------
export class ApiError extends Error {}
let lost = null;
export const onLost = f => { lost = f; };
async function call(method, path, body, raw) {
  let r, data;
  try {
    r = await fetch('/api/' + path, { method, headers: method === 'GET' ? {} : { 'X-Pokersolver': '1' }, body: raw ? body : body === undefined ? undefined : JSON.stringify(body), cache: 'no-store' });
    data = r.headers.get('content-type')?.startsWith('text/') ? await r.text() : await r.json();
  } catch { lost?.(); const e = new ApiError('Keine Verbindung zum Programm.'); e.lost = true; throw e; }
  if (!r.ok) throw new ApiError(data?.error || data?.fehler || 'Das hat nicht geklappt.');
  return data;
}
export const query = o => { const p = new URLSearchParams(); for (const [k, v] of Object.entries(o || {})) if (v !== '' && v !== undefined && v !== null) p.set(k, v); const s = p.toString(); return s ? '?' + s : ''; };
export const get = (path, params) => call('GET', path + query(params));
export const post = (path, body, params) => call('POST', path + query(params), body);
export const upload = (path, data, params) => call('POST', path + query(params), data, true);
export const sleep = ms => new Promise(r => setTimeout(r, ms));
// Manche Anfragen brauchen erst eine Preflop-Lösung. Dann wird gewartet und noch einmal gefragt.
export async function withTable(ask, show, alive = () => true) {
  for (let first = true; alive(); first = false) {
    const r = await ask();
    if (!r.pending) { if (!first) show?.(null); return r; }
    for (;;) {
      const s = await get('preflop/status');
      if (s.error) throw new ApiError(s.error);
      show?.(s);
      if (!s.running || !alive()) break;
      await sleep(350);
    }
  }
  throw Object.assign(new ApiError('Abgebrochen'), { quiet: true });
}

// ---- Zahlen und Zeiten ---------------------------------------------------------
const formats = {};
export function num(x, digits = 1, min = digits) {
  if (x === null || x === undefined || !Number.isFinite(x)) return '';
  const key = digits + '/' + min;
  const f = formats[key] ||= new Intl.NumberFormat('de-DE', { maximumFractionDigits: digits, minimumFractionDigits: Math.min(min, digits) });
  let s = f.format(x); if (/^-0(,0*)?$/.test(s)) s = s.slice(1);
  return s.replace('-', '\u2212');
}
export const int = x => num(x, 0);
export const signed = (x, d = 1) => (x > 0 && num(x, d) !== num(0, d) ? '+' : '') + num(x, d);
export const bb = (x, d) => num(x, d ?? (Math.abs(x) >= 100 ? 0 : 1), d ?? 0) + ' bb';
export const pct = (x, d = 0) => num(100 * x, d) + ' %';
export const size = b => b >= 1e9 ? num(b / 1e9, 1) + ' GB' : b >= 1e6 ? num(b / 1e6, 0) + ' MB' : num(b / 1e3, 0) + ' KB';
export const span = s => s < 1 ? 'unter 1 s' : s < 90 ? int(s) + ' s' : s < 5400 ? int(s / 60) + ' min' : num(s / 3600, 1) + ' h';
export const day = t => t ? new Date(t * 1000).toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' }) : '';
export const moment = t => t ? new Date(t * 1000).toLocaleString('de-DE', { day: '2-digit', month: '2-digit', year: '2-digit', hour: '2-digit', minute: '2-digit' }) : '';
export const plural = (n, one, many) => int(n) + ' ' + (n === 1 ? one : many);
export function readNum(s) { const x = parseFloat(String(s).replace(/\s/g, '').replace(',', '.')); return Number.isFinite(x) ? x : NaN; }

// ---- Meldungen und Dialoge -----------------------------------------------------
export function toast(text, kind = '') {
  const box = document.getElementById('meldungen');
  const el = h('div', { cls: 'meldung ' + kind }, kind === 'fehler' ? icon('circle-alert') : icon('check'), h('span', text), h('button', { type: 'button', 'aria-label': 'Schließen', onclick: () => el.remove() }, icon('x')));
  box.append(el);
  while (box.children.length > 4) box.firstChild.remove();
  setTimeout(() => el.remove(), kind === 'fehler' ? 9000 : 4500);
}
export function fail(e) { if (e?.quiet || e?.lost) return; if (!(e instanceof ApiError)) console.error(e); toast(e instanceof ApiError ? e.message : 'Da ist etwas schiefgegangen: ' + (e?.message || e), 'fehler'); }

export function dialog(title, content, { width, onclose } = {}) {
  const id = 'd' + Math.random().toString(36).slice(2);
  const el = h('dialog', { 'aria-labelledby': id, style: width ? { '--breite': width } : {} });
  const close = v => { el.returnValue = v === undefined ? '' : String(v); el.close(); };
  el.append(h('div', { cls: 'innen' }, h('header', h('h2', { id }, title), h('button', { type: 'button', cls: 'knopf still nur-icon', 'aria-label': 'Schließen', onclick: () => close() }, icon('x'))), content));
  el.addEventListener('close', () => { el.remove(); onclose?.(el.returnValue); });
  el.addEventListener('mousedown', e => { if (e.target === el) close(); });
  document.body.append(el); el.showModal();
  return { el, close };
}
export function ask(title, text, yes, danger) {
  return new Promise(done => {
    let ok = false;
    const d = dialog(title, h('div', { cls: 'stapel' }, h('p', text), h('div', { cls: 'knopfreihe' }, button(yes, () => { ok = true; d.close(); }, { cls: danger ? 'gefahr' : 'haupt' }), button('Abbrechen', () => d.close()))), { onclose: () => done(ok) });
  });
}
export function askText(title, label, value = '', yes = 'Speichern') {
  return new Promise(done => {
    let out = null;
    const inp = h('input', { type: 'text', value, maxlength: 100, required: true });
    const d = dialog(title, h('form', { cls: 'stapel', onsubmit: e => { e.preventDefault(); if (inp.value.trim()) { out = inp.value.trim(); d.close(); } } }, h('label', { cls: 'feld' }, h('span', label), inp), h('div', { cls: 'knopfreihe' }, h('button', { type: 'submit', cls: 'knopf haupt' }, yes), button('Abbrechen', () => d.close()))), { onclose: () => done(out) });
    inp.select();
  });
}

// ---- Felder --------------------------------------------------------------------
export const field = (label, input, hint) => h('label', { cls: 'feld' }, h('span', label), input, hint && h('small', hint));
export function select(options, value, onchange, props = {}) {
  const el = h('select', { onchange: () => onchange?.(el.value), ...props }, options.map(o => { const [v, t] = Array.isArray(o) ? o : [o, o]; return h('option', { value: String(v) }, t); }));
  el.value = String(value ?? ''); if (el.selectedIndex < 0 && el.options.length) el.selectedIndex = 0;
  return el;
}
export const check = (label, value, onchange) => h('label', { cls: 'haken' }, h('input', { type: 'checkbox', checked: value, onchange: e => onchange(e.target.checked) }), label);
// Eine Auswahl als Knopfreihe. options: [Wert, Text, Hinweis, gesperrt]
export function choice(options, value, onchange, label, cls = '') {
  const b = options.map(([v, t, tip, off]) => h('button', { type: 'button', disabled: off, title: tip, onclick: () => { if (v === value) return; value = v; mark(); onchange(v); } }, t));
  const mark = () => b.forEach((x, i) => x.setAttribute('aria-pressed', String(options[i][0] === value)));
  const el = h('div', { cls: 'wahl ' + cls, role: 'group', 'aria-label': label }, b); mark();
  el.set = v => { value = v; mark(); };
  return el;
}
export function tabs(items, value, onchange, label) {
  const b = items.map(([v, t]) => h('button', { type: 'button', role: 'tab', 'aria-selected': String(v === value), onclick: () => onchange(v) }, t)), el = h('div', { cls: 'reiter', role: 'tablist', 'aria-label': label }, b);
  el.addEventListener('keydown', e => { const d = e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0; if (!d) return; b[(b.indexOf(document.activeElement) + d + b.length) % b.length]?.focus(); });
  return el;
}
// Schieberegler mit gefüllter Spur
export function slider(value, oninput, props = {}) {
  const el = h('input', { type: 'range', min: 0, max: 100, step: 1, ...props }), fill = () => el.style.setProperty('--wert', 100 * (el.value - el.min) / (el.max - el.min) + '%');
  el.value = value; el.addEventListener('input', () => { fill(); oninput(+el.value); }); fill(); el.set = v => { el.value = v; fill(); };
  return el;
}
// Kleines Fenster unter einem Knopf, schließt beim Klick daneben
export function klappe(anchor, content, { width } = {}) {
  const el = h('div', { cls: 'klappe', popover: 'auto', style: width ? { width } : {} }, content); (anchor.closest('dialog') || document.body).append(el);
  const place = () => { const r = anchor.getBoundingClientRect(), w = el.offsetWidth, t = el.offsetHeight; el.style.left = Math.max(6, Math.min(innerWidth - w - 6, r.left)) + 'px'; el.style.top = (r.bottom + 6 + t < innerHeight ? r.bottom + 6 : Math.max(6, r.top - t - 6)) + 'px'; };
  el.addEventListener('toggle', e => { if (e.newState === 'closed') { anchor.removeAttribute('aria-expanded'); el.remove(); } });
  el.showPopover(); place(); anchor.setAttribute('aria-expanded', 'true');
  return { el, close: () => { if (el.isConnected) el.hidePopover(); }, place };
}
export const debounce = (f, ms = 250) => { let t; return (...a) => { clearTimeout(t); t = setTimeout(() => f(...a), ms); }; };
export const loading = text => h('p', { cls: 'laedt' }, h('span', { cls: 'dreht' }), ' ', text || 'Lädt');
export function progress(text, done, total) { return h('div', { cls: 'stapel dicht', style: { width: 'min(100%, 26rem)' } }, h('p', text), h('progress', { max: total || 1, value: done || 0, 'aria-label': text }), h('p', { cls: 'klein leise zahl' }, total ? `${int(done)} von ${int(total)}` : '')); }
export const store = {
  get(k, d) { try { const v = localStorage.getItem('ps.' + k); return v === null ? d : JSON.parse(v); } catch { return d; } },
  set(k, v) { try { localStorage.setItem('ps.' + k, JSON.stringify(v)); } catch { /* voll oder gesperrt: dann eben nicht */ } },
};
export async function copyText(text) { try { await navigator.clipboard.writeText(text); toast('Kopiert'); } catch { const t = h('textarea', { value: text }); document.body.append(t); t.select(); document.execCommand('copy'); t.remove(); toast('Kopiert'); } }

// ---- Aufbau einer Seite --------------------------------------------------------
// Kopfzeile: Titel, Reiter, Zusatz, rechts die Knöpfe
export const head = (title, { tabs: t, sub, right } = {}) => h('header', { cls: 'kopf' }, title instanceof Node ? title : h('h1', title), t, sub && h('span', { cls: 'unter zahl' }, sub), right && h('div', { cls: 'rechts' }, right));
// Fläche. cls: buehne (dunkler, für Matrix und Tisch), eng
export const pane = (cls, ...kids) => h('section', { cls: 'tafel ' + cls }, kids);
export const empty = (title, text, ...buttons) => h('div', { cls: 'leerseite' }, h('h2', title), [].concat(text).map(t => h('p', t)), buttons.length ? h('div', { cls: 'knopfreihe' }, buttons) : null);
export const figure = (label, value, unit, tip, cls) => h('div', { title: tip }, h('dt', label), h('dd', { cls }, value, unit ? h('small', ' ' + unit) : null));
export const facts2 = list => h('dl', { cls: 'fakten liste2' }, list.filter(Boolean).map(([a, b]) => h('div', h('dt', a), h('dd', b))));
// Zeigt von hinten nur so viele Kinder, wie ganz hineinpassen
export function fitKids(box, least = 1) { const f = () => { const all = [...box.children]; all.forEach(x => { x.hidden = false; }); if (!wide()) return; while (all.length > least && box.scrollHeight > box.clientHeight + 1) all.pop().hidden = true; }; new ResizeObserver(f).observe(box); return box; }
const roomy = matchMedia('(min-width: 1240px) and (min-height: 580px)');
export const wide = () => roomy.matches;

// Spalte mit Tisch und Urteil: wird es eng, weicht erst der Tisch einer Zeile mit den Karten, dann rückt der Text zusammen
export function fitStage(box) {
  const rem = () => parseFloat(getComputedStyle(document.documentElement).fontSize), over = () => box.scrollHeight > box.clientHeight + 1, flat = () => { const t = box.querySelector('.tischplatz'); return t && t.clientHeight < 17.5 * rem(); };
  const f = () => { box.classList.remove('ohne-tisch', 'dichter', 'dichter2'); if (!wide()) return; if (over() || flat()) box.classList.add('ohne-tisch'); for (const c of ['dichter', 'dichter2']) if (over()) box.classList.add(c); };
  new ResizeObserver(f).observe(box); return f;
}
export const fitted = box => { fitStage(box); return box; };

// Tabelle, die genau so viele Zeilen zeigt, wie hineinpassen, und sonst blättert.
// load(ab, anzahl) liefert {rows, total}, auch als Versprechen. Das Mausrad blättert.
export function pagedTable({ cols, row, load, start = 0, zh = 2.5, onpage, extra, none }) {
  let from = start, limit = 0, total = 0, turn = 0, rowPx = 0, wheel = 0, shown = [];
  const thead = h('thead', h('tr', cols)), body = h('tbody'), table = h('table', thead, body), frame = h('div', { cls: 'rahmen' }, table), count = h('span'), more = h('span', { cls: 'rechts', style: { 'margin-left': 'auto' } }, extra);
  const back = button('', () => go(from - limit), { icon: 'chevron-left', cls: 'klein nur-icon', label: 'Vorige Seite' }), next = button('', () => go(from + limit), { icon: 'chevron-right', cls: 'klein nur-icon', label: 'Nächste Seite' });
  const el = h('div', { cls: 'liste', style: { '--zh': zh + 'rem' } }, frame, h('div', { cls: 'blaettern' }, back, next, count, more));
  const fits = () => wide() ? Math.max(2, Math.min(200, Math.floor((frame.clientHeight - thead.offsetHeight + 1) / (rowPx || zh * parseFloat(getComputedStyle(document.documentElement).fontSize) + 1)))) : 25;
  const go = f => { from = Math.max(0, f); onpage?.(from); return draw(); };
  async function draw() {
    const mine = ++turn; limit = fits(); const r = await load(from, limit); if (mine !== turn || !el.isConnected) return;
    total = r.total; if (from && from >= total) { from = Math.max(0, total - limit); return draw(); }
    shown = r.rows; clear(body, shown.length ? shown.map((x, i) => row(x, from + i)) : h('tr', h('td', { colspan: cols.length, cls: 'leise' }, none || 'Nichts gefunden.')));
    const px = body.rows[0]?.getBoundingClientRect().height; if (px && shown.length && Math.abs(px - rowPx) > 0.5) { rowPx = px; if (fits() !== limit) return draw(); }
    back.disabled = from === 0; next.disabled = from + limit >= total; back.hidden = next.hidden = total <= shown.length; count.textContent = total > shown.length ? `${int(from + 1)} bis ${int(from + shown.length)} von ${int(total)}` : '';
  }
  frame.addEventListener('wheel', e => { if (!wide() || total <= limit) return; e.preventDefault(); const t = Date.now(); if (t - wheel < 140) return; wheel = t; if (e.deltaY > 0 && !next.disabled) go(from + limit); else if (e.deltaY < 0 && from) go(from - limit); }, { passive: false });
  new ResizeObserver(() => { const px = shown.length && body.rows[0]?.getBoundingClientRect().height; if (px) rowPx = px; if (limit && fits() !== limit) draw(); }).observe(frame);
  queueMicrotask(() => { if (!limit) requestAnimationFrame(() => { if (!limit) draw(); }); });
  return { el, draw, go, thead, get from() { return from; }, get rows() { return shown; }, get limit() { return limit; } };
}
// Fester Inhalt in derselben Tabelle
export const pagedRows = (rows, opt) => pagedTable({ ...opt, load: (a, n) => ({ rows: rows.slice(a, a + n), total: rows.length }) });
