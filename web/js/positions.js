// Preflop-Lösung nach Position und Situation lesen, statt sich durch die Zugfolge zu klicken.
import { h, clear, get, post, button, select, field, choice, withTable, progress, loading, klappe, store, pct, num, copyText, askText, toast } from './lib.js';
import { actionColors, actionName, classCount, dot } from './cards.js';
import { rangePreview } from './matrix.js';

export const POS = { 2: ['SB', 'BB'], 3: ['BTN', 'SB', 'BB'], 4: ['CO', 'BTN', 'SB', 'BB'], 5: ['HJ', 'CO', 'BTN', 'SB', 'BB'], 6: ['UTG', 'HJ', 'CO', 'BTN', 'SB', 'BB'], 7: ['UTG', 'LJ', 'HJ', 'CO', 'BTN', 'SB', 'BB'], 8: ['UTG', 'UTG1', 'LJ', 'HJ', 'CO', 'BTN', 'SB', 'BB'], 9: ['UTG', 'UTG1', 'UTG2', 'LJ', 'HJ', 'CO', 'BTN', 'SB', 'BB'] };
export const DEPTHS = [8, 12, 16, 20, 30, 45, 70, 100, 150, 220].map(d => [d, d + ' bb']); // dieselben Tiefen wie bei der Bewertung
export const PLAYERS = [2, 3, 4, 5, 6, 7, 8, 9].map(n => [n, n === 2 ? 'Heads-up' : n + ' Spieler']);
export const SITS = [['open', 'Eröffnen', 'Alle vor dir haben gefoldet'], ['limp', 'Gegen Limp', 'Einer vor dir ist nur mitgegangen'], ['raise', 'Gegen Raise', 'Einer vor dir hat erhöht'], ['3bet', 'Gegen 3-Bet', 'Du hast erhöht, einer hinter dir erhöht noch einmal'], ['4bet', 'Gegen 4-Bet', 'Du hast ge-3-bettet, der Eröffner erhöht noch einmal'], ['5bet', 'Gegen 5-Bet', 'Du hast ge-4-bettet, der Gegner erhöht noch einmal']];
export const sitName = s => SITS.find(x => x[0] === s)?.[1] || '';

// Gegner, die zu dieser Situation passen: vor dir für Limp, Raise und 4-Bet, hinter dir für 3-Bet und 5-Bet
export function foes(n, hero, sit) { const p = POS[n], i = p.indexOf(hero); return sit === 'open' ? [] : sit === '3bet' || sit === '5bet' ? p.slice(i + 1) : p.slice(0, i); }
export const sitOk = (n, hero, sit) => sit === 'open' ? POS[n].indexOf(hero) < n - 1 : foes(n, hero, sit).length > 0;
const offered = (S, sit) => (!S.only || S.only.includes(sit)) && sitOk(S.players, S.hero, sit);
export function settle(S) { // unmögliche Auswahl geradeziehen
  const p = POS[S.players]; if (!p.includes(S.hero)) S.hero = p.includes('BTN') ? 'BTN' : p[0];
  if (!offered(S, S.sit)) S.sit = (SITS.find(x => offered(S, x[0])) || SITS[0])[0];
  const f = foes(S.players, S.hero, S.sit); if (!f.includes(S.opp)) S.opp = f.includes('BTN') ? 'BTN' : f.at(-1) || '';
  return S;
}
export const sayLine = S => S.sit === 'open' ? `${S.hero} eröffnet` : `${S.hero} gegen ${S.opp}-${{ limp: 'Limp', raise: 'Raise', '3bet': '3-Bet', '4bet': '4-Bet', '5bet': '5-Bet' }[S.sit]}`;

// Lösung öffnen. config: {players, depth, ...}. show zeigt den Stand, falls erst gerechnet wird.
export async function openBook(config, show, alive) {
  const r = await withTable(async () => { const x = await post('preflop/open', { config }); return x.ready ? x : { pending: true }; }, show, alive), cache = new Map();
  const node = async path => { const k = path.join('.'); if (!cache.has(k)) cache.set(k, await get('preflop/node', { id: r.id, path: k })); return cache.get(k); };
  // Weg zu einer Stelle: alle anderen folden
  const walk = async (hero, sit, opp) => {
    const path = []; let acted = 0;
    for (let guard = 0; guard < 40; guard++) {
      const n = await node(path); if (n.kind !== 'action') return null;
      const who = n.players[n.player].pos; let want = 'fold';
      if (who === hero) { if (acted === { open: 0, limp: 0, raise: 0, '3bet': 1, '4bet': 1, '5bet': 2 }[sit]) return { path, node: n }; acted++; want = 'raise'; }
      else if (who === opp) want = sit === 'limp' ? 'call' : 'raise';
      const find = f => n.actions.findIndex(f); let a = want === 'raise' ? find(x => x.kind === 'raise' && !x.allin) : find(x => x.kind === want);
      if (a < 0 && want === 'raise') a = find(x => x.kind === 'raise'); if (a < 0 && want === 'fold') a = find(x => x.kind === 'check'); if (a < 0) return null;
      path.push(a);
    }
    return null;
  };
  return { id: r.id, node, walk };
}
// Mitgehen, bevor jemand geraist hat, heißt Limp
export const called = (a, n) => a.kind === 'call' && !n.line.some(l => l.kind === 'raise') && !a.allin ? 'Limp' : actionName(a, { unit: '' });
// Gewichte auf 5 % runden, das hält den Text der Range kurz
export const tidy = w => w.map(x => Math.min(1, Math.round(x * 20) / 20));

const COLS = { 2: 2, 3: 3, 4: 4, 5: 5, 6: 3, 7: 4, 8: 4, 9: 5 };
export const posGrid = (n, value, onchange, label, usable) => { const c = choice(POS[n].map(p => [p, p, undefined, usable ? !usable.includes(p) : false]), value, onchange, label, 'raster'); c.style.gridTemplateColumns = `repeat(${COLS[n]}, minmax(0, 1fr))`; return c; };

// Felder für Tisch, Stacks, Position, Situation und Gegner. S wird direkt geändert.
export function spotFields(S, onchange, { table = true } = {}) {
  const el = h('div', { cls: 'stapel' });
  const draw = () => {
    if (!S.free) settle(S); const set = (k, v) => { S[k] = v; S.free = false; draw(); onchange(); }, sits = choice(SITS.map(([v, t, tip]) => [v, t, tip, !offered(S, v)]), S.free ? '' : S.sit, v => set('sit', v), 'Situation', 'raster'); sits.style.gridTemplateColumns = '1fr 1fr';
    const group = (label, x) => h('div', { cls: 'feld' }, h('span', label), x);
    clear(el, table ? h('div', { cls: 'zweispaltig', style: { gap: '.7rem' } }, field('Tisch', select(PLAYERS, S.players, v => set('players', +v))), field('Stacks', select(DEPTHS.some(d => d[0] === S.depth) ? DEPTHS : [...DEPTHS, [S.depth, num(S.depth, 1, 0) + ' bb']].sort((a, b) => a[0] - b[0]), S.depth, v => set('depth', +v)))) : null,
      group('Position', posGrid(S.players, S.hero, v => set('hero', v), 'Position')), group('Situation', sits), S.free || S.sit === 'open' ? null : group('Gegner', posGrid(S.players, S.opp, v => set('opp', v), 'Gegner', foes(S.players, S.hero, S.sit))));
  };
  draw(); return { el, draw };
}

// Knopf, der eine Range aus der Preflop-Lösung holt. done(text, bezeichnung)
export function preflopButton(done, { label = 'Aus Preflop', cls = 'klein', hero } = {}) {
  return button(label, e => {
    const S = { players: 6, depth: 100, hero: 'BTN', sit: 'open', opp: '', act: '', ...store.get('ausPreflop', {}), ...(hero ? { hero } : {}) }; let run = 0, text = '', books = {};
    const side = h('div', { cls: 'stapel dicht', style: { width: '13rem' } }), f = spotFields(S, () => load());
    const k = klappe(e.currentTarget, h('div', { style: { display: 'grid', 'grid-template-columns': '17rem 13rem', gap: '1.2rem' } }, f.el, side), { width: 'min(34rem, 94vw)' });
    const load = async () => {
      const mine = ++run, alive = () => mine === run && k.el.isConnected; store.set('ausPreflop', S); clear(side, loading());
      try {
        const key = S.players + '/' + S.depth, book = books[key] ||= await openBook({ players: S.players, depth: S.depth }, s => { if (alive()) clear(side, s ? progress('Diese Lösung wird einmalig gerechnet', s.done, s.total) : loading()); }, alive);
        const r = await book.walk(S.hero, S.sit, S.opp); if (!alive()) return; if (!r) { clear(side, h('p', { cls: 'leise' }, 'Diese Lage kommt in der Lösung nicht vor.')); return; }
        const n = r.node, p = n.players[n.player], col = actionColors(n.actions, n.pot), names = n.actions.map(a => called(a, n)), acts = n.actions.map((a, i) => ({ a, i })).filter(x => x.a.kind !== 'fold'); if (!acts.some(x => x.a.kind + x.a.allin === S.act)) S.act = (acts.find(x => x.a.kind === 'raise') || acts[0]).a.kind + !!(acts.find(x => x.a.kind === 'raise') || acts[0]).a.allin;
        const draw = () => {
          const x = acts.find(y => y.a.kind + y.a.allin === S.act), w = tidy(p.w.map((v, c) => v * p.s[x.i][c])), share = w.reduce((s, v, c) => s + v * classCount(c), 0) / 1326;
          const pick = choice(acts.map(y => [y.a.kind + y.a.allin, [dot(col[y.i]), ' ', names[y.i]]]), S.act, v => { S.act = v; store.set('ausPreflop', S); draw(); }, 'Aktion', 'hoch');
          clear(side, pick, rangePreview(w, 'Range', c => ({ parts: w[c] > 0 ? [[col[x.i], 1]] : [], h: w[c] })), h('p', { cls: 'zahl leise' }, pct(share, 1) + ' der Hände'), button('Übernehmen', async () => { text = (await post('range/format', { cls: w })).text; k.close(); done(text, `${sayLine(S)}, ${names[x.i]}`); }, { cls: 'haupt' })); k.place();
        };
        draw();
      } catch (x) { if (alive() && !x.quiet) clear(side, h('p', { cls: 'minus' }, x.message)); }
    };
    load();
  }, { cls, icon: 'grid-3x3', title: 'Range aus der Preflop-Lösung übernehmen' });
}

// Menü: eine Range kopieren, speichern oder im Editor öffnen. items: [{name, color, label, text()}], text liefert ein Versprechen
export function rangeMenu(anchor, title, items) {
  const line = x => h('div', { cls: 'leiste' }, x.color ? dot(x.color) : null, h('span', { cls: 'dehnbar' }, x.name), button('', async () => copyText(await x.text()), { cls: 'klein still nur-icon', icon: 'copy', label: `${x.name} kopieren` }),
    button('', async () => { const t = await x.text(); k.close(); const n = await askText('Range speichern', 'Name', x.label); if (n) { await post('items/save', { kind: 'range', name: n, data: t }); toast('Range gespeichert'); } }, { cls: 'klein still nur-icon', icon: 'save', label: `${x.name} speichern` }),
    button('', async () => { const t = await x.text(); store.set('neueRange', { name: x.label, text: t }); k.close(); location.hash = '#/equity/ranges'; }, { cls: 'klein still nur-icon', icon: 'pencil-line', label: `${x.name} bearbeiten` }));
  const k = klappe(anchor, h('div', { cls: 'stapel dicht', style: { width: '19rem' } }, h('h3', title), items.map(line))); return k;
}
