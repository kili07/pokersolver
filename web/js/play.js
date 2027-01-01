// Ganze Hände gegen den Solver spielen: frei ab Preflop oder gegen die gerade offene Lösung.
import { h, clear, get, post, button, pane, num, bb, signed, select, field, check, choice, withTable, loading, store, plural, empty, fitted, fail } from './lib.js';
import { hole, table, verdict, actionName, cardOf, cards, split, comboCards, COMBO, dealPlan } from './cards.js';
import { verdictBox, optionRows, facts, rangeStage, tableLine, MADE, DRAW } from './decision.js';
import { lineSoFar } from './replay.js';
import { STREET } from './words.js';
import { POS, DEPTHS, PLAYERS } from './positions.js';
import { answers, nextButton, askView, comboOf, waitTable, dealerOf } from './practice.js';
import { go } from './app.js';

// Gemeinsamer Ablauf. source: {form, deal(alive), act(id, i), ranges(id, i), more(d, i)}
function game(body, ctx, score, source) {
  let run = 0, instant = store.get('sofort', true), hands = 0, shown = 0; // shown: so viele Karten liegen schon auf dem Tisch
  const tableOf = (s, seen, open) => table({ seen, board: s.board, pot: s.pot, button: dealerOf(s.players), players: s.players.map((p, i) => ({ pos: p.pos, stack: p.stack, bet: s.over ? 0 : p.bet, folded: p.folded, hero: i === s.hero, turn: s.turn && i === s.hero, cards: i === s.hero ? hole(p.cards) : p.cards ? hole(p.cards) : p.folded ? null : ['?', '?'], note: s.over && !open && p.net !== undefined && Math.abs(p.net) > 0.005 ? h('b', { cls: 'zahl ' + (p.net > 0 ? 'plus' : 'minus') }, signed(p.net, 1) + ' bb') : null })) });
  const lineOf = (s, seen) => s.log.length ? lineSoFar(s.log.map(a => ({ ...a, pos: s.players[a.p].pos })), s.board, seen) : null;
  const said = d => `${STREET[d.street]} ${actionName(d.options[d.played], { pot: d.street ? d.pot : 0 })}`;
  const deal = async () => {
    const id = ++run, alive = () => ctx.alive() && id === run; let r;
    try { r = await source.deal(alive); } catch (e) { if (alive()) clear(body, h('div', { cls: 'blatt b-uebung' }, pane('', h('p', e.message)), pane('', source.form()))); return; }
    shown = 0; if (alive() && r) play(r.id, r.state, alive);
  };
  const play = (id, s, alive) => {
    const seen = shown, wait = dealPlan(s.board.length, seen).end; shown = s.board.length;
    if (s.over) { hands++; const end = () => result(id, s, alive, s.decisions.length - 1); if (wait && !s.players[s.hero].folded) runout(s, seen, wait, alive, end); else end(); return; }
    const me = s.players[s.hero], top = Math.max(...s.players.map(p => p.bet)), call = Math.min(top - me.bet, me.stack), last = s.decisions.length - 1, d = s.decisions[last], line = lineOf(s, seen);
    const side = [source.form(), h('div', { cls: 'knopfreihe' }, button('Andere Hand geben', deal, { cls: 'klein', icon: 'refresh-cw' }), check('Sofort bewerten', instant, v => { instant = v; store.set('sofort', v); play(id, s, alive); })),
      line && line.children.length ? h('div', { cls: 'stapel dicht' }, h('h3', 'Bisher'), line) : null,
      instant && d ? h('button', { type: 'button', cls: 'posten', title: 'Erklärung und Ranges ansehen', onclick: () => result(id, s, alive, last) }, h('span', 'Deine letzte Aktion: ', h('b', said(d))), verdict(d.verdict, d.loss)) : null];
    clear(body, askView(tableOf(s, seen), call > 0.001 && (s.street || top > 1) ? `${STREET[s.street]}, ${bb(call)} zu zahlen. Was machst du?` : `${STREET[s.street]}. Was machst du?`, answers(s.options, s.street ? s.pot : 0, call, async i => { const r = await source.act(id, i); if (!alive()) return; score.add(r.decisions.at(-1)); play(id, r, alive); }), side));
  };
  // Nach einem All-in: erst die restlichen Karten aufdecken, dann das Ergebnis zeigen
  const runout = (s, seen, wait, alive, then) => {
    let done = false; const end = () => { if (done || !alive()) return; done = true; then(); }, line = lineOf(s, seen);
    clear(body, askView(tableOf(s, seen, true), 'Die restlichen Karten werden aufgedeckt.', h('div', { cls: 'antworten' }, nextButton('Zum Ergebnis', end)), [source.form(), line && line.children.length ? h('div', { cls: 'stapel dicht' }, h('h3', 'Bisher'), line) : null]));
    setTimeout(end, wait + 900);
  };
  // Auswertung: am Ende der Hand oder zwischendurch für die letzte Aktion
  const result = (id, s, alive, at) => {
    const me = s.players[s.hero], my = hole(me.cards), d = s.decisions[at], loss = s.decisions.reduce((x, y) => x + (y.verdict === 2 || y.verdict === 1 ? y.loss : 0), 0), good = s.decisions.filter(y => y.verdict === 0).length;
    const head = s.over ? h('div', { cls: 'titelzeile' }, h('b', { cls: 'zahl ' + ((me.net ?? 0) < 0 ? 'minus' : 'plus'), style: { 'font-size': '1.5rem' } }, signed(me.net ?? 0, 1) + ' bb'), h('span', { cls: 'leise' }, s.decisions.length ? `${good} von ${plural(s.decisions.length, 'Entscheidung', 'Entscheidungen')} richtig, ${num(loss, 1)} bb verschenkt` : 'Du musstest nichts entscheiden.'), h('span', { cls: 'rechts' }, nextButton('Nächste Hand', deal))) : h('div', { cls: 'titelzeile' }, h('h2', said(d)), h('span', { cls: 'rechts' }, nextButton('Weiter spielen', () => play(id, s, alive))));
    const list = s.over && s.decisions.length > 1 ? h('div', { cls: 'knopfreihe', style: { gap: '.35rem' } }, s.decisions.map((x, i) => button([said(x), verdict(x.verdict, x.loss, 'kurz')], () => result(id, s, alive, i), { cls: 'klein', pressed: i === at }))) : null;
    const line = tableLine(my, s.board, `Pot ${bb(s.pot)}`);
    if (!d) { clear(body, h('div', { cls: 'blatt b-uebung' }, pane('buehne', tableOf(s), head), pane('', source.form()))); return; }
    const st = rangeStage(() => source.ranges(id, at), { combo: comboOf(my), pot: d.street ? d.pot : 0 });
    clear(body, h('div', { cls: 'blatt b-loesung' }, fitted(pane('', tableOf(s), line, head, list, verdictBox(d), optionRows(d, i => st.spot(i)), facts(d), source.more ? h('div', { cls: 'knopfreihe' }, source.more(id, at)) : null)), st.el));
  };
  return { deal, stop: () => { run++; } };
}

// ---- Frei spielen, Preflop oder ab einer späteren Straße ------------------------------
export async function play(body, ctx, score) {
  const cfg = { players: 6, depth: 100, start: 'preflop', hero: '', villain: '', pot: '', place: '', role: '', ...store.get('spiel', {}) }, box = h('div', { cls: 'stapel' });
  const draw = () => {
    const late = cfg.start !== 'preflop', any = [['', 'Zufällig']], pos = POS[cfg.players], set = (k, v) => { cfg[k] = v; store.set('spiel', cfg); draw(); };
    clear(box, choice([['preflop', 'Preflop'], ['flop', 'Flop'], ['turn', 'Turn'], ['river', 'River']], cfg.start, v => { cfg.pot = ''; set('start', v); }, 'Beginn der Hand', 'breit'),
      h('div', { cls: 'zweispaltig', style: { gap: '.6rem .7rem' } }, field('Tisch', select(PLAYERS, cfg.players, v => { cfg.hero = cfg.villain = ''; set('players', +v); })), field('Stacks', select(DEPTHS, cfg.depth, v => set('depth', +v))), field('Deine Position', select([...any, ...pos.map(p => [p, p])], cfg.hero, v => set('hero', v))),
        late ? field('Gegner', select([...any, ...pos.filter(p => p !== cfg.hero).map(p => [p, p])], cfg.villain, v => set('villain', v))) : null, field(late ? 'Pot' : 'Situation', select(late ? [['', 'Alle Pots'], ['srp', 'Raise-Pot'], ['3bet', '3-Bet-Pot'], ['4bet', '4-Bet-Pot'], ['limp', 'Limp-Pot']] : [['', 'Alles'], ['open', 'Eröffnen'], ['srp', 'Gegen Raise'], ['3bet', 'Gegen 3-Bet'], ['limp', 'Gegen Limp']], cfg.pot, v => set('pot', v))),
        late ? field('Lage', select([['', 'Egal'], ['ip', 'In Position'], ['oop', 'Ohne Position']], cfg.place, v => set('place', v))) : null, late ? field('Rolle', select([['', 'Egal'], ['agg', 'Du hast geraist'], ['def', 'Gegner hat geraist']], cfg.role, v => set('role', v))) : null));
  };
  draw();
  const g = game(body, ctx, score, { form: () => box, deal: alive => withTable(() => post('play/start', cfg), waitTable(body, cfg.players, cfg.depth), alive), act: (id, i) => post('play/act', { id, option: i }), ranges: (id, i) => get('play/ranges', { id, i }) });
  const seats = POS[cfg.players], hero = Math.max(0, seats.indexOf(cfg.hero || 'BTN'));
  clear(body, askView(table({ pot: 1.5, button: dealerOf(seats.map(pos => ({ pos }))), players: seats.map((pos, i) => ({ pos, stack: cfg.depth - (pos === 'SB' ? 0.5 : pos === 'BB' ? 1 : 0), bet: pos === 'SB' ? 0.5 : pos === 'BB' ? 1 : 0, hero: i === hero, cards: ['?', '?'] })) }), 'Du spielst gegen Gegner, die sich an die Solver-Lösung halten.', h('div', { cls: 'antworten' }, nextButton('Hand geben', g.deal)), [box, h('p', { cls: 'leise' }, 'Jede deiner Aktionen wird bewertet. Die Einstellungen gelten ab der nächsten Hand.')]));
  return g.stop;
}

// ---- Gegen die offene Lösung des Solvers ------------------------------------------------
const draw1 = list => { const t = list.reduce((a, b) => a + b, 0); let x = Math.random() * t; for (let i = 0; i < list.length; i++) { x -= list[i]; if (x <= 0) return i; } return list.length - 1; };
// Dasselbe Urteil wie im Rechenkern (review.cpp, judge und errorLimit)
export function judge(d, limit = d.street ? Math.max(0.1, [0, 0.03, 0.022, 0.012][d.street] * d.pot) : 0.2) {
  let best = -1e9, at = -1; for (let round = 0; round < 2 && at < 0; round++) d.options.forEach((o, i) => { if ((round || o.f >= 0.05) && o.ev > best) { best = o.ev; at = i; } });
  const p = d.options[d.played], q = d.options[at], big = o => o.kind === 'bet' || o.kind === 'raise', max = limit * (big(p) && big(q) ? 2 : 1); let loss = Math.max(0, best - p.ev);
  const v = loss > max && p.f < 0.1 ? 2 : loss > 0.4 * max && p.f < 0.25 ? 1 : 0; if (v !== 2 && p.f >= 0.25) loss = Math.min(loss, max);
  return { ...d, best: at, loss, verdict: v };
}
export async function against(body, ctx, score) {
  const s = await get('spot/status'); if (!ctx.alive()) return;
  if (s.none || !s.ready || s.running) { clear(body, empty(s.running ? 'Der Solver rechnet noch' : 'Keine Lösung offen', s.running ? 'Sobald die Rechnung fertig ist, kannst du hier gegen sie spielen.' : 'Rechne im Solver einen Spot oder öffne einen gespeicherten. Hier spielst du ihn dann Hand für Hand, und jede Entscheidung wird mit der Lösung verglichen.', button(s.running ? 'Zum Solver' : 'Spot auswählen', () => go(s.running ? 'solver' : 'solver/neu'), { cls: 'haupt', icon: 'cpu' }))); return; }
  const cfg = await get('spot/config'); if (!ctx.alive()) return;
  const names = (/^(\w+) gegen (\w+)/.exec(cfg.name || '') || [0, 'OOP', 'IP']).slice(1), cache = new Map(); let side = store.get('seite', ''), G = null;
  const node = async (path, all) => { const k = path + (all ? '*' : ''); if (!cache.has(k)) { if (cache.size > 80) cache.clear(); cache.set(k, await get('spot/node', { path, alle: all ? 1 : '' })); } return cache.get(k); };
  const state = () => {
    const N = G.N, end = G.end, me = N.players[G.hero], D = G.decisions;
    return { players: [0, 1].map(i => ({ pos: names[i], stack: N.stack[i], bet: N.put[i], folded: end?.fold === i, cards: i === G.hero || end?.show ? G.cards[i] : null, net: end ? end.net[i] : undefined })), hero: G.hero, board: end?.board || N.board, pot: N.pot, street: N.street + 1, options: N.actions, turn: !end, over: !!end, decisions: D, log: G.log, me };
  };
  const step = async a => { const N = G.N, x = N.actions[a]; G.log.push({ s: N.street + 1, p: N.player, a: x.kind, to: x.to, add: x.kind === 'call' ? Math.min(N.put[1 - N.player] - N.put[N.player], N.stack[N.player]) : x.to - N.put[N.player], allin: x.allin }); G.path += (G.path ? '.' : '') + 'a' + a; };
  // Der Gegner spielt nach der Lösung, Karten fallen zufällig, bis du wieder dran bist
  const run = async () => {
    for (;;) {
      const N = G.N = await node(G.path, true);
      if (N.kind === 'action') { if (N.player === G.hero) return; const p = N.players[N.player], i = p.c.indexOf(G.combo[N.player]); await step(draw1(i < 0 ? p.f : p.s.map(x => x[i]))); continue; }
      if (N.kind === 'chance') { const used = new Set([...N.board, ...G.cards.flat()]); let c; do c = cardOf(Math.floor(Math.random() * 52)); while (used.has(c)); G.path += (G.path ? '.' : '') + c; continue; }
      const spent = [0, 1].map(i => cfg.stack - N.stack[i]); let share = [0, 0], board = N.board, fold = -1;
      if (N.kind === 'fold') { fold = G.log.at(-1).p; share[1 - fold] = 1; }
      else { const used = new Set([...board, ...G.cards.flat()]); board = [...board]; while (board.length < 5) { const c = cardOf(Math.floor(Math.random() * 52)); if (!used.has(c)) { used.add(c); board.push(c); } } const r = await post('equity', { ranges: G.cards.map(c => c.join('')), board: board.join(''), dead: '' }); share = r.sides.map(x => x.equity); }
      const pot = N.pot - Math.min(cfg.rake * N.pot, cfg.cap > 0 ? cfg.cap : Infinity); G.end = { fold, show: fold < 0, board, net: [0, 1].map(i => share[i] * pot - spent[i]) }; return;
    }
  };
  const deal = async () => {
    const root = await node('', true), hero = side === '' ? Math.floor(Math.random() * 2) : +side, c = [0, 0], P = root.players; c[hero] = P[hero].c[draw1(P[hero].w)];
    const o = P[1 - hero], hit = k => [COMBO.a[k], COMBO.b[k]].some(x => x === COMBO.a[c[hero]] || x === COMBO.b[c[hero]]); c[1 - hero] = o.c[draw1(o.c.map((k, i) => hit(k) ? 0 : o.w[i]))];
    G = { hero, combo: c, cards: c.map(k => comboCards(k)), path: '', log: [], decisions: [], nodes: [], N: null, end: null }; await run(); return { id: 0, state: state() };
  };
  const act = async (_, a) => {
    const N = G.N, p = N.players[G.hero], i = p.c.indexOf(G.combo[G.hero]), call = Math.max(0, N.put[1 - G.hero] - N.put[G.hero]), ip = G.hero === 1, st = N.street + 1, place = `${STREET[st]}, ${ip ? 'in Position' : 'ohne Position'}${call > 0 ? ', gegen Bet' : ''}`;
    const d = judge({ street: st, spot: place, group: `${STREET[st]} ${call > 0 ? 'gegen Bet' : 'selbst dran'}`, pot: N.pot, call, put: N.put[G.hero], stack: N.stack[G.hero], players: 2, ip, quality: 2, played: a, eq: p.q[i] ?? undefined, made: p.m[i], draw: p.d[i], madeName: MADE[p.m[i]], drawName: DRAW[p.d[i]], options: N.actions.map((x, k) => ({ kind: x.kind, to: x.to, allin: x.allin, ev: p.e[k][i] ?? 0, f: p.s[k][i] ?? 0 })) });
    G.decisions.push(d); G.nodes.push({ N, path: G.path }); post('practice/note', { kind: 'loesung', group: d.group, spot: d.spot, loss: d.loss, pot: d.pot, verdict: d.verdict }).catch(fail);
    await step(a); await run(); return state();
  };
  const ranges = async (_, i) => { const N = await node(G.nodes[i].path), me = G.decisions[i].ip ? 1 : 0; return { actions: N.actions, players: [me, 1 - me].map(k => ({ ...N.players[k], name: names[k], hero: k === me })) }; };
  const form = h('div', { cls: 'stapel' }, h('div', { cls: 'stapel dicht' }, h('h2', cfg.name || 'Offene Lösung'), h('p', cards(split(cfg.board))), h('p', { cls: 'zahl leise' }, `Pot ${bb(cfg.pot)}, Stack ${bb(cfg.stack)}, Abstand zum Optimum ${num(s.expl, 2)} %`)), h('div', { cls: 'feld' }, h('span', 'Du spielst'), choice([['0', names[0], 'Ohne Position, zuerst dran'], ['1', names[1], 'In Position, zuletzt dran'], ['', 'Zufällig']], side, v => { side = v; store.set('seite', v); }, 'Deine Seite', 'breit')), button('Anderen Spot wählen', () => go('solver/neu'), { cls: 'klein', icon: 'cpu' }));
  const g = game(body, ctx, score, { form: () => form, deal, act, ranges, more: (_, i) => button('Diese Stelle im Solver ansehen', () => { location.hash = '#/solver' + (G.nodes[i].path ? '?weg=' + G.nodes[i].path : ''); }, { icon: 'cpu', cls: 'klein' }) });
  clear(body, pane('', loading())); await g.deal(); return g.stop;
}
