// Leaks: in welchen Lagen du auf Dauer Geld verlierst, und in welche Richtung.
import { h, clear, get, head, pane, num, int, pct, select, loading, query, button, tabs, plural, pagedRows, pagedTable, empty } from './lib.js';
import { tendency, tendencyLabel, advice, reliability } from './words.js';
import { cards, split, hole, verdict } from './cards.js';
import { pairBars } from './charts.js';
import { score } from './overview.js';
import { handUrl } from './hands.js';
import { go, onProgress } from './app.js';

const SPAN = [['', 'Alle Hände'], ['30', 'Letzte 30 Tage'], ['90', 'Letzte 90 Tage'], ['365', 'Letztes Jahr']];

export default async function (root, ctx) {
  clear(root, head('Leaks'), pane('', loading()));
  let days = ctx.query.get('tage') || '', stakes = ctx.query.get('stakes') || '', open = ctx.query.get('lage') || ''; const mode = ctx.query.get('art') === 'spot' ? 'spot' : 'group';
  const opt = await get('filters'); if (!ctx.alive()) return;
  if (!opt.count) { clear(root, head('Leaks'), empty('Noch keine Hände', 'Hier siehst du, welche Lagen dich auf Dauer am meisten kosten. Dafür brauchst du importierte Hände.', button('Hände importieren', () => go(''), { cls: 'haupt', icon: 'upload' }))); return; }
  const from = () => days ? Math.floor((opt.lastTime || Date.now() / 1000) - days * 86400) : '';
  const url = o => '#/leaks' + query({ art: mode === 'spot' ? 'spot' : '', tage: days, stakes, lage: open, ...o });
  const bar = tabs([['group', 'Nach Lage'], ['spot', 'Einzelne Stellen']], mode, v => { location.hash = url({ art: v === 'spot' ? 'spot' : '', lage: '' }); }, 'Aufteilung');
  const sub = h('span', { cls: 'zahl' });
  const header = head('Leaks', { tabs: bar, right: [sub, select(SPAN, days, v => { days = v; draw(); }, { 'aria-label': 'Zeitraum', style: { width: 'auto' } }), select([['', 'Alle Blinds'], ...opt.stakes.map(([v, n]) => [v, `${v} (${int(n)})`])], stakes, v => { stakes = v; draw(); }, { 'aria-label': 'Blinds', style: { width: 'auto' } })] });
  const left = pane('eng', loading()), right = pane(''); clear(root, header, h('div', { cls: 'blatt b-leaks' }, left, right));

  const detail = g => {
    if (!g) { clear(right); return; }
    const t = tendency(g), n = Math.max(1, g.n), key = mode === 'group' ? { group: g.group } : { spot: g.spot }, filter = { result: 'fehler', sort: 'verlust', ...key, from: from(), stakes };
    const bet = !g.group.includes('gegen') || g.group === 'Preflop gegen Limp', rows = [['Fold', [g.pf, g.sf]], [bet ? 'Check oder Call' : 'Call', [g.pc, g.sc]], [bet ? 'Bet oder Raise' : 'Raise', [g.pr, g.sr]]].filter(([, x]) => x[0] + x[1] > 0.0005 * n).map(([name, x]) => ({ name, a: x[0] / n, b: x[1] / n, tip: `Du ${pct(x[0] / n, 1)}, der Solver mit denselben Händen ${pct(x[1] / n, 1)}` }));
    const err = [['zu oft gefoldet', g.overfold], ['zu oft gecallt', g.overcall], ['zu passiv', g.passive], ['zu viel gesetzt', g.overraise], ['falsche Größe', g.size]].filter(x => x[1]).sort((a, b) => b[1] - a[1]);
    const hands = pagedTable({ zh: 2.5, none: 'In dieser Lage hast du keinen klaren Fehler gemacht.', cols: [h('th', 'Deine teuersten Hände'), h('th', 'Position'), h('th', 'Board'), h('th', { cls: 'r' }, '')], load: (offset, limit) => get('hands', { ...filter, limit, offset }),
      row: r => { const to = handUrl(r, query(filter)); return h('tr', { cls: 'klick', onclick: e => { if (!e.target.closest('a')) location.hash = to; } }, h('td', h('a', { href: to, 'aria-label': 'Hand öffnen' }, cards(hole(r.cards)))), h('td', r.pos), h('td', r.board ? cards(split(r.board)) : h('span', { cls: 'leise' }, 'Kein Flop')), h('td', { cls: 'r' }, verdict(2, r.here ?? r.worst, 'kurz'))); } });
    clear(right, h('div', { cls: 'stapel dicht' }, h('h2', { style: { 'font-size': '1.3rem' } }, g.name), h('p', t && t.share >= 0.4 ? [h('b', tendencyLabel(t.key, g.group) + '. '), advice(g.group, t.key)] : g.err ? 'Die Fehler gehen in verschiedene Richtungen. Sieh dir die einzelnen Hände an.' : 'Hier spielst du sauber.')),
      pairBars(rows, { a: 'Du', b: 'Solver', fmt: x => pct(x) }), err.length ? h('p', { cls: 'klein leise' }, `${plural(g.err, 'Fehler', 'Fehler')}: ${err.map(([a, b]) => `${int(b)} mal ${a}`).join(', ')}.`) : null,
      hands.el, h('div', { cls: 'knopfreihe' }, button('Diese Lage üben', () => go('ueben' + query({ group: g.group })), { cls: 'haupt', icon: 'pencil-line' }), g.err ? button('Alle Fehler als Liste', () => go('haende' + query(filter)), { icon: 'list-ordered' }) : null));
  };
  const draw = async () => {
    const l = await get('leaks', { from: from(), stakes }); if (!ctx.alive()) return;
    const list = (mode === 'group' ? l.groups : l.spots).map(g => ({ ...g, name: mode === 'group' ? g.group : g.spot })).filter(g => mode === 'group' || g.err > 0).sort((a, b) => score(b) - score(a)), per = x => 100 * x / Math.max(1, l.hands);
    clear(sub, h('b', num(per(l.groups.reduce((a, g) => a + g.loss, 0)), 1) + ' bb/100'), ` durch Fehler in ${plural(l.hands, 'Hand', 'Händen')}`);
    if (!list.length) { clear(left, h('p', { cls: 'leise' }, l.hands ? 'Zu dieser Auswahl gibt es noch keine bewerteten Entscheidungen.' : 'Noch keine bewerteten Hände.')); detail(null); return; }
    const max = Math.max(...list.map(g => per(g.loss)), 1e-9); let now = list.find(g => g.name === open) || list[0];
    const show = (g, tr) => { now = g; open = g.name; history.replaceState(null, '', url({})); left.querySelectorAll('tr[aria-selected]').forEach(x => x.removeAttribute('aria-selected')); tr?.setAttribute('aria-selected', 'true'); detail(g); };
    const t = pagedRows(list, { zh: 2.75, cols: [h('th', 'Lage'), h('th', { cls: 'r', title: 'Was diese Lage dich je 100 gespielte Hände kostet, in Big Blinds' }, 'bb/100'), h('th', ''), h('th', { cls: 'r', title: 'Anzahl der klaren Fehler' }, 'Fehler'), h('th', { cls: 'r', title: 'Wie oft du in dieser Lage warst' }, 'Fälle'), h('th', { cls: 'r', title: 'Anteil der Fälle mit Fehler' }, 'Quote'), h('th', 'Richtung'), h('th', { title: 'Ab 20 Fällen zeigt sich eine Tendenz, ab 50 ist sie belastbar' }, 'Aussagekraft')],
      extra: h('span', { cls: 'klein leise' }, 'Lagen mit wenigen Fällen stehen weiter unten, weil dort oft nur Zufall dahintersteckt.'),
      row: g => { const r = reliability(g.n), d = tendency(g), tr = h('tr', { cls: 'klick', 'aria-selected': g === now ? 'true' : undefined, onclick: () => show(g, tr) }, h('td', h('button', { type: 'button', cls: 'link', style: { 'text-decoration': 'none', 'font-weight': 600 } }, g.name)), h('td', { cls: 'r' }, h('b', num(-per(g.loss), 2))), h('td', { style: { width: '17%', 'min-width': '4rem' }, 'aria-hidden': 'true' }, h('div', { style: { height: '.6rem', 'border-radius': '1px', background: 'var(--falsch)', width: Math.max(0.6, 100 * per(g.loss) / max) + '%', opacity: g.n < 20 ? 0.35 : g.n < 50 ? 0.65 : 1 } })), h('td', { cls: 'r' }, int(g.err)), h('td', { cls: 'r' }, int(g.n)), h('td', { cls: 'r' }, pct(g.err / Math.max(1, g.n))), h('td', d && d.share >= 0.4 ? tendencyLabel(d.key, g.group) : ''), h('td', { cls: r.key === 2 ? '' : 'leise' }, ['Noch offen', 'Tendenz', 'Belastbar'][r.key])); return tr; } });
    clear(left, t.el); detail(now);
  };
  await draw();
  return onProgress((s, before) => { if (before.running && !s.running) draw().catch(() => {}); });
}
