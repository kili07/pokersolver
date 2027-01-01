// Verlauf einer Hand: Zustand am Tisch nach jeder Aktion, Aktionen in Worten.
import { h, bb } from './lib.js';
import { ACTION, actionName, table, hole, cards, dealPlan } from './cards.js';
import { STREET } from './words.js';

const BLIND = { ante: 'Ante', sb: 'Small Blind', bb: 'Big Blind', straddle: 'Straddle', dead: 'Toter Blind' };
export const isBlind = a => a.a in BLIND || !(a.a in ACTION);

// Zustand am Tisch, nachdem k Aktionen gespielt sind
export function stateAt(H, k, street) {
  const p = H.players.map(x => ({ pos: x.pos, stack: x.stack, bet: 0, put: 0, folded: false, cards: x.cards, hero: false }));
  let st = 0;
  for (let i = 0; i < k; i++) { const a = H.acts[i]; if (a.s !== st) { p.forEach(x => { x.bet = 0; }); st = a.s; } const q = p[a.p]; q.stack -= a.add; q.put += a.add; q.bet = a.a === 'fold' ? q.bet : a.a === 'ante' ? q.bet : a.to; if (a.a === 'fold') q.folded = true; }
  if (street > st) { p.forEach(x => { x.bet = 0; }); st = street; }
  const pot = p.reduce((s, x) => s + x.put, 0);
  return { p, pot, st, board: st ? H.board.slice(0, st + 2) : [] };
}

export function actText(a) { return a.a === 'fold' || a.a === 'check' ? ACTION[a.a] : a.a in ACTION ? actionName({ kind: a.a, to: a.to, allin: a.allin }, {}) + (a.a === 'call' ? ' ' + bb(a.add) : '') : `${BLIND[a.a] || a.a} ${bb(a.add)}`; }


export const seatOrder = H => [...H.players.keys()].sort((a, b) => H.players[a].order - H.players[b].order);
export const dealerAt = (H, order) => order.indexOf(H.players.findIndex(p => p.pos === 'BTN' || (H.players.length === 2 && p.pos === 'SB')));

// Tisch vor der Aktion k, ohne die Karten der anderen. seen wie bei table
export function tableBefore(H, k, seen) {
  const s = stateAt(H, k, H.acts[k]?.s ?? Math.max(0, H.board.length - 2)), order = seatOrder(H);
  return table({ seen, board: s.board, pot: s.pot, button: dealerAt(H, order), players: order.map(i => ({ pos: s.p[i].pos, stack: s.p[i].stack, bet: s.p[i].bet, folded: s.p[i].folded, hero: i === H.hero, turn: i === H.acts[k]?.p, cards: i === H.hero ? hole(H.players[i].cards) : s.p[i].folded ? null : ['?', '?'] })) });
}

// Bisheriger Verlauf als kurze Zeilen, eine je Straße. acts: [{s, pos, a, to, add, allin}]
// seen wie bei table: Straßen, die gerade ausgeteilt werden, erscheinen erst mit ihren Karten
export function lineSoFar(acts, board, seen) {
  const out = [], plan = dealPlan(board?.length || 0, seen);
  for (let st = 0; st < 4; st++) {
    const l = acts.filter(a => a.s === st && !(st === 0 && a.a === 'fold')); if (!l.length && !(board && board.length >= st + 2 && st)) continue;
    const c = st && board ? (st === 1 ? board.slice(0, 3) : board.slice(st + 1, st + 2)) : [];
    if (st && c.length === 0) continue;
    const late = plan.at[st] && { cls: 'spaet', style: { '--ab': plan.at[st].end + 'ms' } };
    out.push(h('b', late, STREET[st]), h('span', late, c.length ? [cards(c), ' '] : null, l.map(a => `${a.pos} ${a.a === 'call' ? 'Call' : actText({ ...a, add: a.add ?? a.to })}`).join(', ')));
  }
  return h('div', { cls: 'linie' }, out);
}
