// Alle Hände: Liste mit Filtern und Vorschau, Statistik, Verlauf nach Tagen.
import { h, clear, get, post, button, head, pane, num, int, signed, moment, select, field, choice, tabs, debounce, ask, toast, loading, icon, pct, query, plural, pagedTable, pagedRows, klappe, fitKids, figure, empty } from './lib.js';
import { cards, split, hole, className, verdict, actionName } from './cards.js';
import { matrix, heatLegend } from './matrix.js';
import { lineChart, legend } from './charts.js';
import { dropzone } from './overview.js';
import { onProgress, go } from './app.js';
import { STREET } from './words.js';
import { lineSoFar, isBlind, tableBefore } from './replay.js';

const FLAGS = [['', 'Alle Situationen'], ['1', 'Freiwillig im Pot'], ['2', 'Selbst geraist'], ['4', 'Selbst 3-Bet'], ['16', 'Flop gesehen'], ['32', 'Showdown'], ['1024', 'Gegen 3-Bet']];
const RESULT = [['', 'Alle Bewertungen'], ['fehler', 'Mit Fehlern'], ['ohne', 'Fehlerfrei'], ['gewonnen', 'Gewonnen'], ['verloren', 'Verloren'], ['offen', 'Noch nicht bewertet']];
const SORT = [['', 'Neueste zuerst'], ['alt', 'Älteste zuerst'], ['verlust', 'Teuerster Fehler'], ['gewinn', 'Größter Gewinn'], ['netto', 'Größter Verlust'], ['pot', 'Größter Pot']];
export const KEYS = ['q', 'pos', 'stakes', 'players', 'result', 'flags', 'last', 'group', 'spot', 'sort', 'from', 'to', 'star', 'room', 'minloss'];
export const filterOf = q => Object.fromEntries(KEYS.map(k => [k, q.get(k) || '']));
const VIEWS = [['', 'Liste'], ['statistik', 'Statistik'], ['tage', 'Verlauf']];

// Spalten und Zeile der Handliste, auch für die Beispiele unter Leaks
export const HAND_COLS = () => [h('th', 'Karten'), h('th', 'Position'), h('th', 'Board'), h('th', { cls: 'r' }, 'Ergebnis'), h('th', { cls: 'r' }, 'Pot'), h('th', 'Bewertung'), h('th', 'Blinds'), h('th', 'Zeit')];
// Adresse einer Hand. Ist nach einer Lage gefiltert, öffnet sie sich an dieser Stelle.
export const handUrl = (r, link) => '#/hand/' + r.id + link + (r.at === undefined ? '' : (link ? '&' : '?') + 'i=' + r.at);
export function handRow(r, link, hover, short) {
  const url = handUrl(r, link);
  return h('tr', { cls: 'klick', 'data-id': r.id, onclick: e => { if (!e.target.closest('a')) location.hash = url; }, onpointerenter: hover && (() => hover(r)) },
    h('td', h('a', { href: url, 'aria-label': 'Hand öffnen', onfocus: hover && (() => hover(r)) }, cards(hole(r.cards)))), h('td', r.pos, r.star ? h('span', { cls: 'leise' }, ' ', icon('star', 'Gemerkt')) : null), h('td', r.board ? cards(split(r.board)) : h('span', { cls: 'leise' }, 'Kein Flop')),
    h('td', { cls: 'r ' + (r.net > 0.005 ? 'plus' : r.net < -0.005 ? 'minus' : '') }, signed(r.net, 1)), short ? null : h('td', { cls: 'r' }, num(r.pot, 1)),
    h('td', r.state === 1 ? r.err ? h('span', verdict(2, r.here ?? r.worst), r.err > 1 ? h('span', { cls: 'leise' }, ` und ${r.err - 1} mehr`) : null) : h('span', { cls: 'leise' }, 'Fehlerfrei') : h('span', { cls: 'leise' }, r.state === 0 ? 'Offen' : 'Nicht bewertbar')),
    short ? null : h('td', { cls: 'zahl leise' }, r.stakes + (r.tourn ? '' : ' ' + r.cur)), h('td', { cls: 'zahl leise' }, moment(r.time)));
}

export default async function (root, ctx) {
  const f = filterOf(ctx.query), view = ctx.query.get('ansicht') || '', clean = () => query({ ansicht: view });
  const nav = o => { location.hash = '#/haende' + query({ ...f, ...o, ansicht: view }); };
  const bar = tabs(VIEWS, view, v => { location.hash = '#/haende' + query({ ...f, ansicht: v }); }, 'Ansicht');
  clear(root, head('Hände', { tabs: bar }), pane('', loading()));
  const opt = await get('filters'); if (!ctx.alive()) return;
  if (!opt.count) { clear(root, head('Hände'), h('div', { cls: 'leerseite' }, dropzone(() => go('haende?neu=' + Date.now()), true))); return; }

  // ---- Filter in einer Zeile ----
  const pick = (k, list, label) => select(list, f[k], v => nav(k === 'group' ? { group: v, spot: '' } : { [k]: v }), { 'aria-label': label, cls: f[k] ? 'gesetzt' : '' }), count = (k, all) => [['', all], ...opt[k].map(([v, n]) => [v, `${v} (${int(n)})`])];
  const search = h('input', { type: 'search', value: f.q, placeholder: 'AKs, TT+, Handnummer', 'aria-label': 'Karten oder Handnummer' }); search.addEventListener('input', debounce(() => nav({ q: search.value.trim() }), 600));
  const date = (k, label) => { const v = f[k] ? new Date(+f[k] * 1000 - (k === 'to' ? 1000 : 0)) : null; return field(label, h('input', { type: 'date', value: v ? `${v.getFullYear()}-${String(v.getMonth() + 1).padStart(2, '0')}-${String(v.getDate()).padStart(2, '0')}` : '', onchange: e => { const d = e.target.value ? new Date(e.target.value + 'T00:00') : null; if (d && k === 'to') d.setDate(d.getDate() + 1); nav({ [k]: d ? Math.floor(d / 1000) : '' }); } })); };
  const hidden = ['from', 'to', 'players', 'last', 'flags', 'star'].filter(k => f[k]).length, active = KEYS.some(k => f[k] && k !== 'sort');
  const more = e => klappe(e.currentTarget, h('div', { cls: 'felder', style: { width: '25rem', 'max-width': '82vw' } }, date('from', 'Von'), date('to', 'Bis'), field('Spieler am Tisch', pick('players', count('players', 'Alle'))), field('Gespielt bis', pick('last', [['', 'Egal'], ['1', 'Mindestens Flop'], ['2', 'Mindestens Turn'], ['3', 'Bis River']])), field('Situation', pick('flags', FLAGS)), field('Gemerkt', pick('star', [['', 'Egal'], ['1', 'Nur gemerkte']]))));
  const filters = h('div', { cls: 'leistenplatz' }, search, pick('result', RESULT, 'Bewertung'), pick('pos', count('pos', 'Alle Positionen'), 'Position'), pick('stakes', count('stakes', 'Alle Blinds'), 'Blinds'), pick('group', [['', 'Alle Lagen'], ...opt.groups.map(([v, n]) => [v, `${v} (${int(n)})`])], 'Lage'), view === '' ? pick('sort', SORT, 'Sortierung') : null,
    button(hidden ? `Mehr Filter (${hidden})` : 'Mehr Filter', more, { icon: 'sliders-horizontal', cls: 'klein' }), active ? button('Zurücksetzen', () => { location.hash = '#/haende' + clean(); }, { cls: 'still klein', icon: 'x' }) : null);
  const sum = h('span', { cls: 'zahl' }), top = (...right) => head('Hände', { tabs: bar, sub: f.spot ? 'Nur diese Stelle: ' + f.spot : null, right: [sum, ...right] });
  const filterBlatt = (cls, ...kids) => h('div', { cls: 'blatt ' + cls }, filters, kids);

  if (view === 'statistik') return stats();
  if (view === 'tage') return days();

  // ---- Liste mit Vorschau ----
  const side = pane('eng', h('p', { cls: 'leise' }, 'Zeige auf eine Hand, dann siehst du hier ihre Entscheidungen.')), cache = new Map(), link = query(f); let shown = 0;
  const wipe = button('', async () => { const r = list.total; if (await ask(active ? 'Diese Hände löschen?' : 'Alle Hände löschen?', `${plural(r, 'Hand wird', 'Hände werden')} mit allen Bewertungen und Übungen aus dem Programm entfernt. Deine Dateien bleiben unberührt.`, 'Löschen', true)) { const p = { ...f }; delete p.sort; if (!active) p.alle = 1; await post('hands/delete', {}, p); toast('Gelöscht'); location.hash = '#/haende?neu=' + Date.now(); } }, { cls: 'still klein nur-icon', icon: 'trash-2', label: active ? 'Diese Hände löschen' : 'Alle Hände löschen' });
  const list = { total: 0 };
  const preview = debounce(async r => {
    if (!ctx.alive() || shown === r.id) return; shown = r.id; tab.el.querySelectorAll('tr[aria-selected]').forEach(t => t.removeAttribute('aria-selected')); tab.el.querySelector(`tr[data-id="${r.id}"]`)?.setAttribute('aria-selected', 'true');
    if (!cache.has(r.id)) { if (cache.size > 80) cache.clear(); cache.set(r.id, await get('hand', { id: r.id })); } if (shown !== r.id || !ctx.alive()) return;
    const d = cache.get(r.id), H = d.hand, D = d.review?.decisions || [], open = i => { location.hash = `#/hand/${r.id}${query({ ...f, i })}`; };
    clear(side, h('div', { cls: 'titelzeile' }, h('span', { style: { 'font-size': '1.35rem' } }, h('span', { cls: 'karten' }, cards(hole(r.cards), 'gross'))), h('h2', r.pos), h('b', { cls: 'zahl rechts ' + (r.net < 0 ? 'minus' : 'plus'), style: { 'font-size': '1.3rem' } }, signed(r.net, 1) + ' bb')),
      h('div', { cls: 'mini' }, tableBefore(H, r.at ?? (D.find(x => x.verdict === 2) || D.at(-1))?.i ?? H.acts.length)),
      h('div', { cls: 'fuellt', style: { overflow: 'hidden' } }, D.length ? D.map(x => h('button', { type: 'button', cls: 'posten', onclick: () => open(x.i), title: 'Diese Entscheidung ansehen' }, h('span', h('b', STREET[x.street] + ' '), x.options?.[x.played] ? actionName(x.options[x.played], { pot: x.street ? x.pot : 0 }) : ''), verdict(x.verdict, x.loss), x.verdict === 2 || x.verdict === 1 ? h('span', { cls: 'rat' }, 'Besser: ' + actionName(x.options[x.best], { pot: x.street ? x.pot : 0 })) : null)) : h('p', { cls: 'leise' }, d.review?.note || (r.state === 0 ? 'Diese Hand wird noch bewertet.' : 'Hier gab es nichts zu entscheiden.')),
        h('div', { cls: 'trenn', style: { 'margin-top': '.8rem' } }, lineSoFar(H.acts.filter(a => !isBlind(a)).map(a => ({ ...a, pos: H.players[a.p].pos })), H.board))),
      h('div', { cls: 'knopfreihe' }, button('Hand öffnen', () => { location.hash = handUrl(r, link); }, { cls: 'klein haupt' }), h('span', { cls: 'klein leise zahl' }, `${H.room || ''} ${H.id || ''}`)));
  }, 90);
  const tab = pagedTable({ cols: HAND_COLS(), zh: 2.65, start: +(ctx.query.get('ab') || 0), none: 'Zu diesen Filtern gibt es keine Hand.', extra: wipe, row: r => handRow(r, link, preview),
    onpage: p => history.replaceState(null, '', '#/haende' + query({ ...f, ab: p || '' })),
    load: async (offset, limit) => { const r = await get('hands', { ...f, limit, offset }); list.total = r.total; clear(sum, h('b', plural(r.total, 'Hand', 'Hände')), r.total ? [', ', h('b', { cls: r.net < 0 ? 'minus' : 'plus' }, signed(r.net, 1) + ' bb'), r.errors ? `, ${int(r.errors)} Fehler für ${num(r.loss, 0)} bb` : '', r.open ? `, ${int(r.open)} offen` : ''] : null); if (r.rows[0]) queueMicrotask(() => { shown = 0; preview(r.rows[0]); }); return r; } });
  clear(root, top(), filterBlatt('b-haende', pane('eng', tab.el), side));
  let mark = Date.now(); return onProgress((s, before) => { if ((before.running && !s.running) || (s.running && Date.now() - mark > 8000)) { mark = Date.now(); tab.draw(); } });

  // ---- Statistik ----
  async function stats() {
    clear(root, top(), filterBlatt('b-statistik', pane('buehne', loading()), pane('')));
    const s = await get('stats', f); if (!ctx.alive()) return; const a = s.all, rate = (x, y) => y ? num(100 * x / y, 1) : '';
    if (!a.n) { clear(root, top(), filterBlatt('', pane('', h('p', 'Zu diesen Filtern gibt es keine Hand.')))); return; }
    clear(sum, h('b', plural(a.n, 'Hand', 'Hände')));
    const C = [['Hände', null, x => int(x.n)], ['bb/100', 'Ergebnis in Big Blinds je 100 Hände', x => h('b', { cls: x.net < 0 ? 'minus' : 'plus' }, signed(100 * x.net / Math.max(1, x.n), 1))], ['Bereinigt', 'Ergebnis, wenn bei jedem All-in dein Anteil am Pot zählt, in bb/100', x => signed(100 * x.ev / Math.max(1, x.n), 1)], ['Fehler', 'Was deine Fehler kosten, in bb/100', x => x.reviewed ? num(-100 * x.loss / x.reviewed, 1) : ''],
      ['VPIP', 'Freiwillig Geld in den Pot gelegt, in Prozent', x => rate(x.vpip, x.n)], ['PFR', 'Vor dem Flop geraist, in Prozent', x => rate(x.pfr, x.n)], ['3-Bet', 'Gegen einen Raise noch einmal erhöht, in Prozent der Gelegenheiten', x => rate(x.bet3, x.bet3c)], ['Fold 3B', 'Nach eigenem Raise gegen eine 3-Bet gefoldet, in Prozent', x => rate(x.fold3, x.faced3)], ['Steal', 'Aus CO, BTN oder SB als Erster geraist, in Prozent', x => rate(x.steal, x.stealc)], ['C-Bet', 'Am Flop als Angreifer weiter gesetzt, in Prozent', x => rate(x.cbet, x.cbetc)], ['WTSD', 'Vom Flop bis zum Showdown gegangen, in Prozent', x => rate(x.sd, x.flop)], ['W$SD', 'Am Showdown gewonnen, in Prozent', x => rate(x.wonsd, x.sd)]];
    const line = (name, x, all) => h('tr', h('td', all ? h('b', name) : name), C.map(c => h('td', { cls: 'r' }, c[2](x)))), block = (title, rows) => h('div', { style: { 'padding-bottom': '1.3rem' } }, h('table', h('thead', h('tr', h('th', title), C.map(c => h('th', { cls: 'r', title: c[1] }, c[0])))), h('tbody', rows)));
    const ORDER = ['UTG', 'UTG1', 'UTG2', 'LJ', 'HJ', 'CO', 'BTN', 'SB', 'BB'], rank = k => { const i = ORDER.indexOf(k); return i < 0 ? 99 : i; }, pos = [...s.pos].sort((x, y) => rank(x.key) - rank(y.key));
    const by = Array(169).fill(null); s.cls.forEach(c => { if (+c.key >= 0) by[+c.key] = c; }); let mode = 'net';
    const lupe = h('dl', { cls: 'kennzahlen', style: { margin: '0 -1.2rem' } }), say = k => { const c = by[k]; clear(lupe, c ? [figure('Hand', className(k)), figure('Gespielt', int(c.n), 'mal'), figure('Ergebnis', signed(c.net, 1), 'bb', null, c.net < 0 ? 'minus' : 'plus'), figure('Bereinigt', signed(c.ev, 1), 'bb'), figure('Fehler', num(-c.loss, 1), 'bb'), figure('Nicht gefoldet', rate(c.vpip, c.n), '%')] : h('div', h('dt', 'Startklasse'), h('dd', { style: { 'font-size': '1.1rem', 'font-stretch': '98%', 'line-height': '2.2' } }, 'Zeige in der Matrix auf eine Hand. Ein Klick öffnet die Liste.'))); };
    const m = matrix({ label: 'Ergebnis je Startklasse', pick: k => { location.hash = '#/haende' + query({ ...f, q: className(k) }); }, hover: say }), leg = h('div');
    const drawM = () => { const max = Math.max(1, ...s.cls.map(c => Math.abs(mode === 'loss' ? c.loss : c.net))); m.draw(k => { const c = by[k]; if (!c) return {}; if (mode === 'vpip') return { parts: c.vpip ? [['call', 1]] : [], h: c.vpip / c.n, sub: num(100 * c.vpip / c.n, 0) }; const v = mode === 'loss' ? -c.loss : c.net; return { heat: 0.5 + 0.5 * Math.sign(v) * Math.sqrt(Math.abs(v) / max), sub: num(v, 0) }; }, k => by[k] ? signed(by[k].net, 1) + ' bb' : 'nie gespielt'); clear(leg, mode === 'vpip' ? h('div', { cls: 'legende' }, 'Wie oft du die Hand gespielt statt gefoldet hast, in Prozent') : heatLegend(mode === 'loss' ? 'Teure Fehler' : 'Verloren', mode === 'loss' ? 'Keine Fehler' : 'Gewonnen')); };
    drawM(); say(-1);
    clear(root, top(), filterBlatt('b-statistik', pane('buehne', h('div', { cls: 'titelzeile' }, h('h2', 'Nach Startklasse, in bb'), h('span', { cls: 'rechts' }, choice([['net', 'Ergebnis'], ['loss', 'Fehler'], ['vpip', 'Gespielt']], mode, v => { mode = v; drawM(); }, 'Anzeige'))), m.el, leg),
      pane('', fitKids(h('div', { cls: 'fuellt', style: { overflow: 'hidden' } }, block('Position', [...pos.map(p => line(p.key, p)), line('Alle', a, true)]), block('Blinds', s.stakes.slice(0, 6).map(p => line(p.key, p))))), lupe)));
  }

  // ---- Verlauf nach Tagen und Monaten ----
  async function days() {
    clear(root, top(), filterBlatt('', pane('', loading())));
    const [s, g] = await Promise.all([get('stats', f), get('graph', f)]); if (!ctx.alive()) return; const a = s.all; clear(sum, h('b', plural(a.n, 'Hand', 'Hände')));
    if (!a.n) { clear(root, top(), filterBlatt('', pane('', h('p', 'Zu diesen Filtern gibt es keine Hand.')))); return; }
    const P = k => g.points.map(p => [p[0], p[k]]), series = [{ name: 'Ergebnis', color: 'reihe1', points: P(1) }, { name: 'All-in bereinigt', color: 'reihe2', points: P(2) }, { name: 'Mit Showdown', color: 'reihe3', points: P(5), tip: 'Nur Hände, die bis zum Aufdecken gingen' }];
    let by = s.days.length > 45 ? 'monat' : 'tag'; const box = h('div', { cls: 'fuellt', style: { display: 'flex' } }), names = k => by === 'tag' ? k.split('-').reverse().join('.') : new Date(k + '-15').toLocaleDateString('de-DE', { month: 'long', year: 'numeric' });
    const rows = () => { if (by === 'tag') return s.days; const m = new Map(); for (const d of s.days) { const k = d.key.slice(0, 7), x = m.get(k) || { key: k }; for (const q in d) if (q !== 'key') x[q] = (x[q] || 0) + d[q]; m.set(k, x); } return [...m.values()]; };
    const span = k => { const [y, m, d] = k.split('-').map(Number), from = new Date(y, m - 1, d || 1), to = d ? new Date(y, m - 1, d + 1) : new Date(y, m, 1); return { from: Math.floor(from / 1000), to: Math.floor(to / 1000) }; };
    const draw = () => clear(box, pagedRows(rows(), { zh: 2.5, cols: [h('th', by === 'tag' ? 'Tag' : 'Monat'), ...['Hände', 'Ergebnis', 'bb/100', 'Bereinigt', 'Fehler', 'Verloren'].map((t, i) => h('th', { cls: 'r', title: [null, 'in Big Blinds', null, 'All-in bereinigt, in bb/100', 'Anzahl der klaren Fehler', 'Was die Fehler gekostet haben, in bb'][i] }, t))], row: x => h('tr', { cls: 'klick', title: 'Hände aus diesem Zeitraum öffnen', onclick: () => { location.hash = '#/haende' + query({ ...f, ...span(x.key) }); } }, h('td', { cls: 'zahl' }, names(x.key)), h('td', { cls: 'r' }, int(x.n)), h('td', { cls: 'r ' + (x.net < 0 ? 'minus' : 'plus') }, h('b', signed(x.net, 1))), h('td', { cls: 'r' }, signed(100 * x.net / x.n, 1)), h('td', { cls: 'r' }, signed(100 * x.ev / x.n, 1)), h('td', { cls: 'r' }, int(x.errors)), h('td', { cls: 'r' }, num(x.loss, 1))) }).el);
    draw(); clear(root, top(), filterBlatt('b-tage', pane('', h('div', { cls: 'titelzeile' }, h('h2', 'Verlauf in Big Blinds'), h('span', { cls: 'rechts' }, legend(series))), lineChart({ series, title: 'Verlauf in Big Blinds', unit: ' bb', fx: (v, tip) => tip ? 'Hand ' + int(v) : int(v), fy: (v, d) => num(v, d ?? 0) })),
      pane('eng', h('div', { cls: 'titelzeile' }, h('h2', 'Nach Zeitraum'), h('span', { cls: 'rechts' }, choice([['tag', 'Tage'], ['monat', 'Monate']], by, v => { by = v; draw(); }, 'Aufteilung'))), box)));
  }
}
