// Start: Navigation, Seitenwechsel, Stand der Analyse.
import { h, clear, icon, get, post, button, ask, fail, onLost, toast, store, num, int, span, dialog, plural, upload, head, empty } from './lib.js';
import { applyLook } from './look.js';
import './tipp.js';

const PAGES = [
  ['', 'Übersicht', 'house', () => import('./overview.js')],
  ['haende', 'Hände', 'list-ordered', () => import('./hands.js')],
  ['leaks', 'Leaks', 'droplets', () => import('./leaks.js')],
  ['ueben', 'Üben', 'pencil-line', () => import('./practice.js')],
  ['solver', 'Solver', 'cpu', () => import('./solver.js')],
  ['preflop', 'Preflop', 'grid-3x3', () => import('./preflop.js')],
  ['equity', 'Equity', 'scale', () => import('./equity.js')],
  ['einstellungen', 'Optionen', 'settings', () => import('./settings.js')],
];
const HIDDEN = { hand: ['haende', () => import('./hand.js')] };

const main = document.getElementById('inhalt'), rand = document.getElementById('rand');
const work = h('div', { hidden: true }), due = h('span', { cls: 'anzahl', hidden: true });
let cleanup = null, visit = 0, ended = false;

// Vier Felder einer Range-Matrix, auf der Spitze wie ein Karo
function logo() { const t = document.createElement('template'); t.innerHTML = '<svg viewBox="0 0 32 32" aria-hidden="true"><g transform="rotate(45 16 16)"><rect x="5.5" y="5.5" width="10" height="10" rx="1" fill="var(--haupt)"/><rect x="16.5" y="5.5" width="10" height="10" rx="1" fill="var(--messing)"/><rect x="5.5" y="16.5" width="10" height="10" rx="1" fill="var(--tinte3)"/><rect x="16.5" y="16.5" width="10" height="10" rx="1" fill="var(--haupt)"/></g></svg>'; return t.content.firstChild; }

function buildNav() {
  const place = ([p, t, i]) => h('li', h('a', { cls: 'ort', href: '#/' + p, 'data-p': p }, icon(i), t, p === 'ueben' ? due : null));
  const quit = async () => { if (await ask('Pokersolver beenden?', 'Laufende Rechnungen werden gestoppt. Deine Hände und Bewertungen sind gespeichert.', 'Beenden')) { ended = true; await post('quit'); cleanup?.(); clear(document.body, h('main', { style: { 'grid-column': '1 / -1' } }, empty('Der Pokersolver ist beendet.', 'Du kannst dieses Fenster schließen.'))); } };
  const light = () => { const l = { ...store.get('look', {}), theme: document.documentElement.dataset.theme === 'dunkel' ? 'hell' : 'dunkel' }; store.set('look', l); applyLook(l); };
  clear(rand, h('a', { cls: 'marke', href: '#/', 'aria-label': 'Pokersolver, zur Übersicht' }, logo()),
    h('nav', { 'aria-label': 'Bereiche' }, h('ul', PAGES.map(place))),
    h('div', { cls: 'unten' }, work, h('div', { cls: 'reihe' }, button('', light, { icon: 'moon', cls: 'still klein nur-icon', label: 'Hell oder dunkel' }), button('', quit, { icon: 'power', cls: 'still klein nur-icon', label: 'Programm beenden' }))));
  rand.querySelectorAll('.unten .knopf').forEach(b => { b.dataset.tipSeite = 'seite'; });
}

export function go(path) { location.hash = '#/' + path; }

async function show() {
  const raw = location.hash.replace(/^#\/?/, ''), [path, q] = raw.split('?'), seg = path.split('/').map(decodeURIComponent);
  const page = PAGES.find(p => p[0] === seg[0]), hidden = HIDDEN[seg[0]];
  if (!page && !hidden) { location.replace('#/'); return; }
  const id = ++visit;
  try { cleanup?.(); } catch (e) { console.error(e); } cleanup = null;
  const active = hidden ? hidden[0] : page[0];
  rand.querySelectorAll('nav a').forEach(a => a.dataset.p === active ? a.setAttribute('aria-current', 'page') : a.removeAttribute('aria-current'));
  const cur = rand.querySelector('nav [aria-current]'); if (rand.scrollWidth > rand.clientWidth) rand.scrollLeft += cur.getBoundingClientRect().left - (rand.clientWidth - cur.offsetWidth) / 2; // Handy: aktiven Punkt in die Mitte
  document.title = (page ? page[1] : 'Hand') + ' | Pokersolver';
  const root = h('div', { cls: 'seite' }); clear(main, root); window.scrollTo(0, 0);
  try {
    const m = await (page ? page[3] : hidden[1])();
    if (id !== visit) return;
    const end = await m.default(root, { seg: seg.slice(1), query: new URLSearchParams(q || ''), alive: () => id === visit && !ended });
    if (id === visit) cleanup = end || null; else end?.();
  } catch (e) { if (id === visit && !e.quiet) { fail(e); if (!root.querySelector('.blatt > *')) root.replaceChildren(head(page ? page[1] : 'Hand'), empty('Das hat nicht geklappt', e.message, button('Zur Übersicht', () => go('')))); } }
}

// ---- Stand der Analyse unten in der Leiste ---------------------------------------
const listeners = new Set();
export const onProgress = f => { listeners.add(f); return () => listeners.delete(f); };
let last = {}, timer = 0;
export const progressNow = () => last;
function ring(share, text, tip) {
  const t = document.createElement('template'); t.innerHTML = '<svg viewBox="0 0 48 48" aria-hidden="true"><circle cx="24" cy="24" r="21"/><circle cx="24" cy="24" r="21" pathLength="100" stroke-dasharray="100"/></svg>';
  t.content.querySelectorAll('circle')[1].setAttribute('stroke-dashoffset', 100 - 100 * share);
  return h('button', { type: 'button', cls: 'ring', title: tip, 'data-tip-seite': 'seite', 'aria-label': tip }, t.content, h('b', text));
}
export async function poll() {
  clearTimeout(timer); if (ended) return;
  let wait = 15000;
  try {
    const [s, p] = [await get('analyze'), await get('practice')], before = last; last = s;
    due.hidden = !p.due; due.textContent = p.due > 99 ? '99+' : p.due; due.setAttribute('aria-label', plural(p.due || 0, 'Übung', 'Übungen') + ' fällig');
    work.hidden = false;
    if (s.running) {
      wait = 1200; const pf = s.phase === 'preflop', all = s.done + s.open, share = pf ? s.pfDone / (s.pfTotal || 1) : s.done / (all || 1);
      clear(work, ring(share, Math.floor(100 * share) + ' %', pf ? `Die Preflop-Lösung wird gerechnet: ${s.detail}` : `${int(s.done)} von ${int(all)} Händen bewertet${s.eta > 5 ? `, noch ${span(s.eta)}` : ''}`));
    } else if (s.error || s.open > 0) {
      const b = button('', () => post('analyze/start').then(() => poll(), fail), { icon: s.error ? 'circle-alert' : 'play', cls: 'nur-icon', title: s.error ? `Analyse gestoppt: ${s.error} Klicke, um weiterzumachen.` : `${plural(s.open, 'Hand ist', 'Hände sind')} noch nicht bewertet. Klicke, um sie zu bewerten.` }); b.dataset.tipSeite = 'seite'; b.style.marginBottom = '.5rem'; clear(work, b);
    } else work.hidden = true;
    for (const f of listeners) f(s, before);
  } catch { wait = 5000; }
  timer = setTimeout(poll, wait);
}

let lostBox = null;
onLost(() => {
  if (ended || lostBox) return;
  lostBox = dialog('Keine Verbindung', h('div', { cls: 'stapel' }, h('p', 'Das Programm antwortet nicht mehr. Vermutlich wurde es beendet. Starte den Pokersolver neu und klicke dann auf Neu verbinden.'), h('div', button('Neu verbinden', () => location.reload(), { cls: 'haupt' }))), { onclose: () => { lostBox = null; } });
});

// Dateien lassen sich auf jeder Seite ins Fenster ziehen
export async function importFiles(files, say = () => {}) {
  const sum = { added: 0, known: 0, skipped: 0, noHero: 0, files: 0, reasons: {} }; let k = 0;
  for (const f of files) {
    say(`Lese ${f.name} (${++k} von ${files.length})`);
    const r = await upload('import', f, { name: f.name });
    sum.added += r.added; sum.known += r.known; sum.skipped += r.skipped + r.broken; sum.noHero += r.noHero; sum.files += r.files; for (const [t, n] of r.reasons) sum.reasons[t] = (sum.reasons[t] || 0) + n;
  }
  poll(); report(sum); return sum;
}
export function report(s) {
  const parts = []; if (s.added) parts.push(plural(s.added, 'neue Hand', 'neue Hände')); if (s.known) parts.push(`${int(s.known)} schon bekannt`); if (s.skipped) parts.push(`${int(s.skipped)} übersprungen`); if (s.noHero) parts.push(`${int(s.noHero)} ohne eigene Karten`);
  if (!parts.length) toast('Keine Handverläufe gefunden. Es müssen Textdateien oder Zip-Dateien aus dem Pokerraum sein.', 'fehler'); else toast(parts.join(', '), s.added || s.known ? '' : 'fehler');
}
addEventListener('dragover', e => { if ([...(e.dataTransfer?.types || [])].includes('Files')) e.preventDefault(); });
addEventListener('drop', e => { const f = [...(e.dataTransfer?.files || [])]; if (!f.length || e.defaultPrevented) return; e.preventDefault(); importFiles(f).then(() => show(), fail); });

applyLook(store.get('look', {}));
buildNav();
addEventListener('hashchange', show);
show(); poll();
