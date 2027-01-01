// Karten, Aktionen, Urteile und die Tischskizze.
import { h, svg, icon, num, bb, dialog, button, clear } from './lib.js';

export const RANKS = 'AKQJT98765432', LOW = '23456789TJQKA', SUITS = 'cdhs';
const RANK_WORD = { A: 'Ass', K: 'König', Q: 'Dame', J: 'Bube', T: 'Zehn' }, SUIT_WORD = { s: 'Pik', h: 'Herz', d: 'Karo', c: 'Kreuz' };
const PIPS = {
  s: 'M8 1C6 4 1.6 6.3 1.6 9.8c0 2 1.5 3.3 3.2 3.3 1 0 1.9-.5 2.4-1.2-.1 1.3-.6 2.3-1.4 3.1h4.4c-.8-.8-1.3-1.8-1.4-3.1.5.7 1.4 1.2 2.4 1.2 1.7 0 3.2-1.3 3.2-3.3C14.4 6.3 10 4 8 1z',
  h: 'M8 14.8C6 12 1.3 9.2 1.3 5.3c0-2.3 1.6-3.9 3.6-3.9C6.3 1.4 7.4 2.2 8 3.5c.6-1.3 1.7-2.1 3.1-2.1 2 0 3.6 1.6 3.6 3.9C14.7 9.2 10 12 8 14.8z',
  d: 'M8 .8 13.3 8 8 15.2 2.7 8z',
  c: 'M8 1a3.1 3.1 0 0 0-2.7 4.7A3.2 3.2 0 1 0 7.2 10.8c-.1 1.7-.6 3.1-1.5 4.2h4.6c-.9-1.1-1.4-2.5-1.5-4.2a3.2 3.2 0 1 0 1.9-5.1A3.1 3.1 0 0 0 8 1z',
};
export const cardWord = c => `${SUIT_WORD[c[1]]} ${RANK_WORD[c[0]] || c[0]}`;
export function pip(s) { return svg('svg', { viewBox: '0 0 16 16', 'aria-hidden': 'true' }, svg('path', { d: PIPS[s] })); }
export function card(c, cls = '') {
  if (!c) return h('span', { cls: 'karte leer ' + cls, 'aria-hidden': 'true' });
  if (c === '?') return h('span', { cls: 'karte zu ' + cls, role: 'img', 'aria-label': 'verdeckte Karte' });
  return h('span', { cls: `karte ${c[1]} ${cls}`, role: 'img', 'aria-label': cardWord(c) }, c[0] === 'T' ? '10' : c[0], pip(c[1]));
}
export const cards = (list, cls) => h('span', { cls: 'karten' }, list.map(c => card(c, cls)));
// Ablauf beim Austeilen: seen Karten liegen schon, der Rest kommt. Der Flop als Stapel, der aufgezogen wird, Turn und River einzeln.
// Ergebnis: Beginn und Ende je Straße in Millisekunden, end = alles liegt. Ohne seen oder bei reduzierter Bewegung liegt alles sofort.
const calm = matchMedia('(prefers-reduced-motion: reduce)');
export function dealPlan(n, seen) {
  const at = {}; let t = 0; if (seen === undefined || seen >= n || calm.matches) return { at, end: 0, from: n };
  for (const [st, first, ms] of [[1, 0, 1150], [2, 3, 620], [3, 4, 620]]) if (n > first && seen <= first) { t += t ? 300 : 120; at[st] = { start: t, end: t + ms }; t += ms; }
  return { at, end: t, from: seen };
}
// Board, dessen neue Karten verdeckt hereinkommen, umgedreht und (beim Flop) aufgezogen werden
function dealtBoard(board, plan) {
  const el = h('span', { cls: 'karten' }, board.map((c, i) => { if (i < plan.from) return card(c); const st = Math.max(1, i - 1); return h('span', { cls: 'wurf ' + (st === 1 ? 'flop' : 'einzeln'), style: { '--ab': plan.at[st].start + 'ms' } }, h('span', { cls: 'dreher' }, card(c), h('span', { cls: 'karte zu', 'aria-hidden': 'true' }))); }));
  // Karten sind verschieden breit: Lage des Stapels und Platz der alten Karten messen, sobald der Tisch steht
  queueMicrotask(() => {
    const k = [...el.children]; if (!el.isConnected) return;
    k.slice(plan.from, 3).forEach(x => x.style.setProperty('--x', k[0].offsetLeft - x.offsetLeft + 'px'));
    if (plan.from) { const last = k[plan.from - 1]; el.style.setProperty('--ruck', (el.offsetWidth - (last.offsetLeft + last.offsetWidth - k[0].offsetLeft)) / 2 + 'px'); el.classList.add('rueckt'); }
  });
  return el;
}
export const split = s => (s || '').match(/../g) || [];
// Eigene Karten: die höhere zuerst
export const hole = l => [...(typeof l === 'string' ? split(l) : l || [])].sort((a, b) => LOW.indexOf(b[0]) - LOW.indexOf(a[0]));
export const cardNo = c => LOW.indexOf(c[0]) * 4 + SUITS.indexOf(c[1]);
export const cardOf = n => LOW[n >> 2] + SUITS[n & 3];

// Alle 1326 Kombinationen in derselben Reihenfolge wie im Rechenkern
export const COMBO = { a: [], b: [], cls: [] };
export function classOf(a, b) { const x = 12 - Math.max(a >> 2, b >> 2), y = 12 - Math.min(a >> 2, b >> 2); return x === y ? x * 14 : (a & 3) === (b & 3) ? x * 13 + y : y * 13 + x; }
for (let b = 1; b < 52; b++) for (let a = 0; a < b; a++) { COMBO.a.push(a); COMBO.b.push(b); COMBO.cls.push(classOf(a, b)); }
export const className = k => { const r = Math.floor(k / 13), c = k % 13; return r === c ? RANKS[r] + RANKS[r] : c > r ? RANKS[r] + RANKS[c] + 's' : RANKS[c] + RANKS[r] + 'o'; };
export const classCount = k => { const r = Math.floor(k / 13), c = k % 13; return r === c ? 6 : c > r ? 4 : 12; };
export const comboCards = i => { const a = cardOf(COMBO.a[i]), b = cardOf(COMBO.b[i]); return COMBO.a[i] >> 2 >= COMBO.b[i] >> 2 ? [a, b] : [b, a]; };

// ---- Aktionen ------------------------------------------------------------------
export const ACTION = { fold: 'Fold', check: 'Check', call: 'Call', bet: 'Bet', raise: 'Raise' };
// Farbe je Aktion: Einsätze werden mit der Größe dunkler
export function actionColors(list, pot) {
  const ag = list.map((a, i) => ({ a, i })).filter(x => x.a.kind === 'bet' || x.a.kind === 'raise');
  const out = list.map(a => a.kind === 'fold' ? 'fold' : a.kind === 'check' || a.kind === 'call' ? 'call' : 'r2');
  const small = ag.filter(x => !x.a.allin);
  small.forEach((x, k) => { out[x.i] = small.length === 1 ? (pot && x.a.kind === 'bet' && x.a.to / pot < 0.45 ? 'r1' : 'r2') : ['r1', 'r2', 'r3'][Math.min(2, Math.round(k * 2 / (small.length - 1)))]; });
  if (small.length === 2) { out[small[0].i] = 'r1'; out[small[1].i] = 'r2'; }
  ag.filter(x => x.a.allin).forEach(x => { out[x.i] = 'r4'; });
  return out;
}
export const actionClass = c => 'a-' + c;
export function actionName(a, { pot, unit = ' bb' } = {}) {
  if (a.kind === 'fold' || a.kind === 'check') return ACTION[a.kind];
  if (a.kind === 'call') return a.allin ? 'Call, All-in' : 'Call';
  const n = num(a.to, a.to >= 100 ? 0 : 1, 0) + unit;
  if (a.allin) return 'All-in ' + n;
  const share = pot && a.kind === 'bet' ? `, ${num(100 * a.to / pot, 0)} % Pot` : a.pct !== undefined && a.kind === 'bet' ? `, ${num(a.pct, 0)} % Pot` : '';
  return (a.kind === 'bet' ? 'Bet ' : 'Raise auf ') + n + share;
}
export const dot = c => h('i', { cls: 'punkt a-' + c });
// Waagerechter Balken mit den Anteilen aller Aktionen
export function mixBar(freq, colors, tall, names, hover) {
  const text = freq.map((f, i) => `${names?.[i] || ''} ${num(100 * f, 0)} %`).join(', ');
  return h('div', { cls: 'balken' + (tall ? ' hoch' : ''), role: 'img', 'aria-label': text }, freq.map((f, i) => f > 0.004 ? h('i', { cls: 'a-' + colors[i], title: names ? `${names[i]}: ${num(100 * f, 1)} %` : undefined, style: { flex: `${f} 1 0` }, onpointerenter: hover && (() => hover(i)), onpointerleave: hover && (() => hover(-1)) }, tall && f >= 0.09 ? num(100 * f, 0) + ' %' : '') : null));
}
// Aktionen als Zeilen: Farbe, Name, Anteil, EV. Beim Überfahren hebt hover(i) die Hände in der Matrix hervor.
// rows: [{name, color, f, ev, best, played, note, click, tip}]
export function actionRows(rows, { hover, ev = true } = {}) {
  return h('div', { cls: 'zuege', role: 'list' }, rows.map((r, i) => h(r.click ? 'button' : 'div', { type: r.click ? 'button' : undefined, role: r.click ? undefined : 'listitem', cls: `zug-zeile a-${r.color}${r.played ? ' gespielt' : ''}${ev ? '' : ' ohne-ev'}`, style: { '--f': r.f ?? 0 }, title: r.tip, onclick: r.click, onpointerenter: hover && (() => hover(i)), onpointerleave: hover && (() => hover(-1)) },
    h('span', { cls: 'name' }, r.name, r.note ? h('small', r.note) : null), h('span', { cls: 'wert' }, r.f === undefined ? '' : num(100 * r.f, r.f > 0 && r.f < 0.0995 ? 1 : 0) + ' %'), ev ? h('span', { cls: 'wert' }, r.ev === undefined || r.ev === null ? '' : r.best ? h('b', num(r.ev, 2)) : num(r.ev, 2)) : null)));
}

// ---- Urteil: Haken, Welle oder Kreuz, wie mit dem Rotstift ----------------------
const MARKS = { richtig: 'M4 13.5l4.5 5L20 5', knapp: 'M3 14c2.5-5 5.5-5 9 0s6.5 5 9 0', falsch: 'M5.5 5.5l13 13.5M18.5 5l-13 14' };
export const verdictKey = v => ['richtig', 'knapp', 'falsch'][v];
// big: true für die große Überschrift, 'kurz' nur Zeichen und Zahl (das Wort steht im Hinweis)
export function verdict(v, loss, big) {
  if (v > 2 || v === undefined) return big === 'kurz' ? null : h('span', { cls: 'leise klein' }, 'ohne Urteil');
  const k = verdictKey(v), word = v === 0 ? 'Richtig' : v === 1 ? 'Knapp' : 'Fehler', lost = num(-Math.abs(loss), Math.abs(loss) < 0.1 ? 2 : 1);
  if (big === 'kurz') return h('span', { cls: 'urteil ' + k, title: v === 0 ? word : `${word}, kostet ${lost.slice(1)} bb`, 'aria-label': v === 0 ? word : `${word} ${lost} bb`, role: 'img' }, svg('svg', { viewBox: '0 0 24 24', 'aria-hidden': 'true' }, svg('path', { d: MARKS[k] })), v === 0 ? null : lost);
  return h('span', { cls: `urteil ${k}${big ? ' gross' : ''}` }, svg('svg', { viewBox: '0 0 24 24', 'aria-hidden': 'true' }, svg('path', { d: MARKS[k] })), v === 0 ? word : `${word} ${num(-Math.abs(loss), Math.abs(loss) < 0.1 ? 2 : 1)} bb`);
}

// ---- Tisch ---------------------------------------------------------------------
// players: [{pos, stack, bet, folded, cards, hero, turn, note}] in Sitzreihenfolge. Hero sitzt immer unten.
// seen: so viele Karten lagen schon, die übrigen werden ausgeteilt. Einsätze der neuen Straße erscheinen erst danach.
export function table({ players, board = [], pot, button: dealer, seen }) {
  const plan = dealPlan(board.length, seen);
  const n = players.length, me = Math.max(0, players.findIndex(p => p.hero)), el = h('div', { cls: 'tisch' }, h('div', { cls: 'filz', 'aria-hidden': 'true' }));
  const at = (k, rx, ry) => { const a = Math.PI / 2 + 2 * Math.PI * k / n; return [50 + rx * Math.cos(a), 48.5 + ry * Math.sin(a)]; }, pos = (x, y) => ({ left: x + '%', top: y + '%' });
  players.forEach((p, i) => {
    const k = (i - me + n) % n, [x, y] = at(k, 40.5, 38.5);
    el.append(h('div', { cls: `sitz${p.hero ? ' ich' : ''}${p.folded ? ' raus' : ''}${p.turn ? ' dran' : ''}`, style: pos(x, y), title: `${p.pos}${p.hero ? ', das bist du' : ''}: ${p.stack <= 0.005 ? 'All-in' : bb(p.stack) + ' dahinter'}${p.bet > 0 ? `, ${bb(p.bet)} gesetzt` : ''}${p.folded ? ', raus' : ''}` },
      p.cards?.length ? cards(p.cards) : null, h('div', { cls: 'schild' }, h('b', p.pos), p.stack <= 0.005 ? 'All-in' : bb(p.stack)), p.note || null));
    if (p.bet > 0) { const [bx, by] = at(k, 25.5, 21); el.append(h('div', { cls: 'einsatz' + (plan.end ? ' spaet' : ''), style: { ...pos(bx, by), '--ab': plan.end + 'ms' } }, num(p.bet, 1, 0))); }
    if (i === dealer) { const [dx, dy] = at(k + 0.34, 30.5, 26.5); el.append(h('div', { cls: 'geber', title: 'Dealer', style: pos(dx, dy) }, 'D')); }
  });
  el.append(h('div', { cls: 'mitte' }, board.length ? plan.end ? dealtBoard(board, plan) : cards(board) : null, pot !== undefined ? h('span', { cls: 'pot' }, 'Pot ' + bb(pot)) : null));
  return h('div', { cls: 'tischplatz' }, el);
}

// ---- Kartenwahl ----------------------------------------------------------------
export function pickCards(title, chosen, max, blocked = [], min = 0) {
  return new Promise(done => {
    let list = [...chosen], out = null;
    const grid = h('div', { cls: 'kartenwahl', role: 'group', 'aria-label': 'Karten' }), top = h('div', { cls: 'knopfreihe' });
    const draw = focus => {
      clear(top, cards([...list, ...Array(Math.max(0, max - list.length)).fill(null)], 'gross'));
      clear(grid, [...'shdc'].flatMap(s => [...RANKS].map(r => r + s)).map(c => h('button', { type: 'button', 'data-c': c, 'aria-pressed': String(list.includes(c)), disabled: blocked.includes(c), onclick: () => { if (list.includes(c)) list = list.filter(x => x !== c); else { if (list.length >= max) list.pop(); list.push(c); } draw(c); } }, card(c))));
      if (focus) grid.querySelector(`[data-c="${focus}"]`)?.focus();
    };
    draw();
    const random = () => { const free = [...RANKS].flatMap(r => [...'shdc'].map(s => r + s)).filter(c => !blocked.includes(c)); list = []; while (list.length < Math.min(max, max === 5 ? 3 : max)) { const c = free[Math.floor(Math.random() * free.length)]; if (!list.includes(c)) list.push(c); } draw(); };
    const d = dialog(title, h('div', { cls: 'stapel' }, top, grid, h('div', { cls: 'knopfreihe' }, button('Übernehmen', () => { if (list.length < min) return; out = list; d.close(); }, { cls: 'haupt' }), button('Zufällig', random, { icon: 'shuffle' }), button('Leeren', () => { list = []; draw(); }))), { width: '44rem', onclose: () => done(out) });
  });
}
