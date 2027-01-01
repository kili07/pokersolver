// Solver: Spot einrichten, rechnen, durch den Baum gehen.
import { h, clear, get, post, button, head, pane, num, int, pct, bb, signed, span, tabs, choice, loading, fail, toast, askText, store, sleep, icon, field, readNum, check, klappe, ask, wide } from './lib.js';
import { cards, card, pip, split, actionColors, actionName, actionRows, dot, COMBO, className, RANKS, cardNo } from './cards.js';
import { matrix, byClass, comboCells, heatLegend, strategyTip, shortAction } from './matrix.js';
import { categories } from './decision.js';
import { lineChart, legend } from './charts.js';
import { setupForm, filesDialog, sides, DEFAULT } from './spotsetup.js';
import { rangeMenu } from './positions.js';
import { go } from './app.js';

const PLACE = ['ohne Position', 'in Position'];
export const bar = v => tabs([['', 'Spot'], ['report', 'Flop-Report']], v, x => go('solver' + (x ? '/' + x : '')), 'Bereich');
const load = () => filesDialog(async name => { try { await post('spot/load', { name }); go('solver?' + Date.now()); } catch (e) { fail(e); } });

export default async function (root, ctx) {
  const tab = ctx.seg[0] || '';
  if (tab === 'report') return (await import('./report.js')).default(root, ctx, bar('report'));
  const s = await get('spot/status'); if (!ctx.alive()) return;
  if (tab === 'neu' || s.none) {
    const f = setupForm(store.get('spot', DEFAULT), { ctx, onstart: async cfg => { await post('spot/start', { config: cfg }); go('solver?' + Date.now()); } });
    clear(root, head('Solver', { tabs: bar(''), right: [s.none ? null : button('Zur offenen Lösung', () => go('solver'), { icon: 'arrow-left' }), button('Gespeicherte', load, { icon: 'folder-open' })] }), f.el); return;
  }
  return view(root, ctx, s, await get('spot/config'));
}

async function view(root, ctx, status, cfg) {
  let path = ctx.query.get('weg') || '', N = null, side = 0, mode = store.get('ansicht', 'strategie'), panel = 'haende', sel = -1, filter = null, follow = true, draft = null, busy = false, seen = -1, runs = null, runKey = '', runMode = 'oop', before = null, curveKind = 'eq', betAt = -1;
  const who = sides(cfg), named = who[0] !== 'OOP', full = i => named ? `${who[i]}, ${PLACE[i]}` : ['Ohne Position', 'In Position'][i], cache = new Map();
  const top = h('div', { cls: 'stapel dicht' }), trail = h('div', { cls: 'pfad' }), stat = h('div', { cls: 'stapel dicht trenn' }), left = pane('eng', top, trail, stat), middle = pane('buehne'), right = pane(''), blatt = h('div', { cls: 'blatt b-solver' }, left, middle, right);
  const head1 = h('div', { cls: 'titelzeile' }), foot = h('div', { cls: 'titelzeile' });
  let room = ''; new ResizeObserver(() => { const t = `${right.clientWidth} ${right.clientHeight}`; if (room && t !== room && panel === 'haende') drawRight(); room = t; }).observe(right); // Fenster anders groß: Listen neu einpassen
  const m = matrix({ label: 'Strategie', pick: k => { sel = sel === k ? -1 : k; m.select(sel); if (sel >= 0 && !['fest', 'haende'].includes(panel)) panel = 'haende'; drawRight(); }, tip: k => cellTip(k) });
  const node = async p => { const key = seen + '|' + p; if (!cache.has(key)) { if (cache.size > 90) cache.clear(); cache.set(key, await get('spot/node', { path: p })); } return cache.get(key); };

  // ---- Stand der Rechnung ----
  const again = async (s, body) => { status = await post('spot/' + s, body || {}); loop(); };
  const remember = async text => { try { const r = await node(''); before = { text, ev: r.players.map(p => p.ev) }; } catch { before = null; } };
  const drawStat = async () => {
    const s = status, done = s.expl >= 0, good = done && s.expl <= s.target * 1.001; let compare = null;
    if (before && !s.running && s.ready && !s.error) { const r = await node(''); compare = h('p', { cls: 'klein zahl', title: 'EV am Anfang des Spots, vor und nach deiner Änderung' }, `${before.text}: `, who.map((n, i) => [i ? ', ' : '', `${n} ${num(before.ev[i], 2)} auf `, h('b', num(r.players[i].ev, 2)), ` bb (${signed(r.players[i].ev - before.ev[i], 2)})`])); }
    clear(stat, h('p', { cls: 'zahl klein', title: done ? `Durchlauf ${int(s.iter)}, ${span(s.seconds)}. So viel könnte ein perfekter Gegner höchstens noch herausholen.` : undefined }, s.running ? [h('span', { cls: 'dreht' }), ' '] : null, h('b', s.running ? 'Rechnet' : s.error ? 'Abgebrochen' : good ? 'Fertig' : 'Angehalten'), s.error ? `: ${s.error}` : done ? `, auf ${num(s.expl, 2)} % vom Pot genau` : ''),
      s.running && s.expl > 0 ? h('progress', { max: 1, value: Math.max(0.02, Math.min(1, Math.log(100 / Math.max(s.expl, s.target)) / Math.log(100 / s.target))), 'aria-label': 'Fortschritt' }) : null, compare,
      h('div', { cls: 'knopfreihe', style: { gap: '.35rem' } }, s.running ? button('Anhalten', async () => { status = await post('spot/stop'); drawStat(); reload(); }, { cls: 'klein', icon: 'square' }) : button(good ? 'Genauer' : 'Weiter', () => again('continue', { target: good ? Math.max(0.05, s.target / 2) : s.target, maxIter: Math.max(s.maxIter, s.iter + 1000) }), { cls: 'klein', icon: 'play', title: good ? 'Mit halber Ungenauigkeit weiterrechnen' : undefined }),
        s.running ? null : button('Speichern', async () => { const n = await askText('Lösung speichern', 'Name', cfg.name ? `${cfg.name}, ${cfg.board}` : `${cfg.board}, Pot ${num(cfg.pot, 1, 0)}`); if (n) { await post('spot/save', { name: n }); toast('Lösung gespeichert'); } }, { cls: 'klein', icon: 'save' }),
        s.running ? null : button('Üben', () => go('ueben/loesung'), { cls: 'klein', icon: 'pencil-line', title: 'Diesen Spot Hand für Hand gegen die Lösung spielen' })),
      s.locks?.length ? h('p', { cls: 'klein' }, icon('lock'), ` ${s.locks.length === 1 ? 'Eine Stelle ist' : s.locks.length + ' Stellen sind'} festgelegt. `, h('button', { type: 'button', cls: 'link', onclick: async () => { await remember('Mit Festlegung'); await post('spot/unlock', { path: '*' }); again('continue'); } }, 'Aufheben')) : null);
  };
  let loopId = 0;
  const loop = async () => {
    const id = ++loopId; let shown = 0;
    while (ctx.alive() && id === loopId) {
      try { status = await get('spot/status'); } catch { return; }
      if (status.none) { go('solver/neu'); return; }
      if (status.ready && !busy && status.version !== seen && (!status.running || Date.now() - shown > 2500)) { shown = Date.now(); await reload(); }
      drawStat().catch(() => {}); if (!status.running) break;
      await sleep(400);
    }
  };
  const reload = async () => { if (!status.ready) { clear(middle, loading('Gleich erscheint die erste Näherung')); return; } seen = status.version; await show(path, true); };

  // ---- Weg durch den Baum ----
  const prefixes = p => { const t = p ? p.split('.') : []; return [''].concat(t.map((_, i) => t.slice(0, i + 1).join('.'))); }, join = (p, t) => (p ? p + '.' : '') + t;
  const goTo = async p => { if (busy) return; follow = true; filter = null; draft = null; await show(p); };
  async function show(p, keep) {
    busy = true;
    try {
      const list = prefixes(p), nodes = []; for (const q of list) nodes.push(await node(q)); if (!ctx.alive()) return;
      path = p; N = nodes.at(-1); if (N.kind === 'action' && (!keep || follow)) { side = N.player; follow = false; }
      history.replaceState(null, '', '#/solver' + (path ? '?weg=' + path : ''));
      const toks = p ? p.split('.') : [];
      clear(top, h('div', cards(N.board, 'gross')), h('p', { cls: 'zahl' }, h('b', 'Pot ' + bb(N.pot)), `, Stack ${bb(Math.min(...N.stack))}`));
      clear(trail, nodes.map((n, i) => {
        const next = toks[i], now = i === nodes.length - 1, line = (label, tip, ...kids) => h('div', { cls: 'stelle' + (now ? ' jetzt' : '') }, h('button', { type: 'button', cls: 'wo', title: tip, onclick: () => goTo(list[i]) }, label), h('div', { cls: 'zuege2' }, kids));
        if (n.kind === 'action') { const col = actionColors(n.actions, n.pot); return line(who[n.player], `${full(n.player)}, Pot ${bb(n.pot)}. Zu dieser Stelle springen.`, n.actions.map((a, k) => h('button', { type: 'button', 'aria-pressed': String(next === 'a' + k), title: `${actionName(a)}${n.players[n.player].f ? ', ' + pct(n.players[n.player].f[k]) + ' der Zeit' : ''}`, onclick: () => goTo(join(list[i], 'a' + k)) }, dot(col[k]), shortAction(a)))); }
        if (n.kind === 'chance') return line(n.street ? 'River' : 'Turn', 'Alle Karten vergleichen', h('button', { type: 'button', 'aria-pressed': String(!!next), onclick: () => goTo(list[i]) }, next ? card(next) : 'Karte wählen'));
        return line({ fold: 'Fold', showdown: 'Ende', allin: 'All-in' }[n.kind], 'Ende dieser Linie', h('span', { cls: 'zahl', style: { padding: '.2rem .5rem' } }, { fold: `${who[1 - n.player]} gewinnt`, showdown: 'Showdown', allin: 'Alle Karten kommen' }[n.kind]));
      }));
      trail.classList.remove('knapp'); if (trail.scrollHeight > trail.clientHeight + 2) trail.classList.add('knapp');
      draw(!keep);
    } catch (e) { if (path || p) { path = ''; busy = false; return show(''); } fail(e); } finally { busy = false; }
  }

  // ---- Matrix ----
  const eqr = p => p.eq > 0.0001 ? p.ev / (N.pot * p.eq) : 0, colors = () => actionColors(N.actions || [], N.pot), names = () => (N.actions || []).map(a => shortAction(a, N.pot));
  const acting = () => N.kind === 'action' && N.player === side, strat = p => draft && N.player === side && draft.path === path ? draft.s : p.s;
  const through = (p, i) => !filter || filter.test(p, i);
  function filtered(p) { if (!filter) return { ...p, s: strat(p) }; const keep = p.c.map((_, i) => through(p, i)), f = l => l?.filter((_, i) => keep[i]); return { ...p, c: f(p.c), w: f(p.w), v: f(p.v), q: f(p.q), m: f(p.m), d: f(p.d), s: strat(p)?.map(f), e: p.e?.map(f) }; }
  let Z = [];
  const cellTip = k => { const z = Z[k]; return z?.w ? strategyTip(k, z, N.actions || [], colors(), N.pot, h('p', { cls: 'zahl' }, `EV ${num(z.v, 2)} bb, Equity ${pct(z.q)}${z.q > 0.005 ? `, EQR ${pct(z.v / (N.pot * z.q))}` : ''}`)) : null; };
  const MODES = [['strategie', 'Strategie', 'Wie oft jede Hand welche Aktion spielt'], ['beides', 'Mit EV', 'Strategie, dazu der EV jeder Hand in bb'], ['ev', 'EV', 'Erwarteter Anteil am Pot in bb ab dieser Stelle'], ['equity', 'Equity', 'Chance, ohne weitere Einsätze zu gewinnen'], ['eqr', 'EQR', 'Wie viel seiner Equity die Hand wirklich in Gewinn umsetzt. Über 100 % holt sie mehr heraus.'], ['range', 'Range', 'Wie viel von jeder Hand noch dabei ist, in Prozent']];
  function draw() {
    if (N.kind === 'chance') { chance(); return; }
    if (!blatt.contains(m.el)) { clear(blatt, left, middle, right); clear(middle, head1, m.el, foot); }
    const act = acting(), now = !act && (mode === 'strategie' || mode === 'beides') ? 'range' : mode;
    clear(head1, choice([[0, who[0], full(0)], [1, who[1], full(1)]], side, v => { side = v; draw(); }, 'Spieler'), h('span', { cls: 'rechts' }, choice(MODES.map(([v, t, tip]) => [v, t, tip, !act && (v === 'strategie' || v === 'beides')]), now, v => { mode = v; store.set('ansicht', v); draw(); }, 'Anzeige', 'eng')));
    const p = filtered(N.players[side]), cols = colors(), nm = names(); Z = byClass(p);
    const most = Math.max(0.001, ...Z.map(z => z?.full || 0)), evs = Z.filter(z => z?.full > 0.003 && z.v !== null).map(z => z.v), lo = Math.min(...evs), hi = Math.max(...evs), mid = N.pot * 0.5, short = v => num(v, Math.abs(v) < 10 ? 1 : 0);
    m.draw(k => {
      const z = Z[k]; if (!z || !(z.full > 0.003)) return {}; const f = Math.min(1, z.full / most);
      if (now === 'strategie' || now === 'beides') return { parts: z.s.map((x, i) => [cols[i], x]), h: f, sub: now === 'beides' && z.v !== null ? short(z.v) : '' };
      if (now === 'range') return { parts: [['call', 1]], h: f, sub: z.full < 0.995 ? num(100 * z.full, 0) : '' };
      if (now === 'equity') return z.q === null ? {} : { heat: z.q, sub: num(100 * z.q, 0) };
      if (z.v === null) return {};
      if (now === 'ev') return { heat: hi > lo ? z.v > mid ? 0.5 + 0.5 * (z.v - mid) / Math.max(0.01, hi - mid) : 0.5 * (z.v - lo) / Math.max(0.01, mid - lo) : 0.5, sub: short(z.v) };
      const r = z.q > 0.005 ? z.v / (N.pot * z.q) : 0; return { heat: Math.max(0, Math.min(1, r / 2)), sub: num(100 * r, 0) };
    }, k => { const z = Z[k]; return z?.w ? (z.s.length ? z.s.map((x, i) => `${nm[i]} ${pct(x)}`).join(', ') + ', ' : '') + `EV ${num(z.v, 2)}, Equity ${pct(z.q)}` : 'nicht in der Range'; });
    m.select(sel);
    clear(foot, now === 'strategie' || now === 'beides' ? h('div', { cls: 'legende' }, nm.map((t, i) => h('span', { cls: 'spitze a-' + cols[i], onpointerenter: () => m.spot(i), onpointerleave: () => m.spot(-1) }, dot(cols[i]), t))) : now === 'range' ? h('span', { cls: 'leise' }, `Range von ${who[side]}, in Prozent`) : heatLegend(...{ ev: [`${num(lo, 1)} bb`, `${num(hi, 1)} bb`], equity: ['0 %', '100 %'], eqr: ['0 %', '200 %'] }[now]),
      h('span', { cls: 'rechts' }, filter ? button(filter.name, () => { filter = null; draw(); }, { cls: 'klein', icon: 'x', title: 'Filter aufheben' }) : null, button('Farben', suitFilter, { cls: 'klein still', title: 'Nur Hände mit bestimmten Farben zeigen' })));
    drawRight();
  }
  function suitFilter(e) {
    const set = (name, test) => { filter = { name, test }; k.close(); draw(); }, has = (p, i, s, n) => +(COMBO.a[p.c[i]] % 4 === s) + +(COMBO.b[p.c[i]] % 4 === s) >= n, W = { s: 'Pik', h: 'Herz', d: 'Karo', c: 'Kreuz' };
    const k = klappe(e.currentTarget, h('div', { cls: 'stapel dicht', style: { width: '17rem' } }, h('h3', 'Nur Hände zeigen mit'), [...'shdc'].map(s => { const n = 'cdhs'.indexOf(s), pic = () => h('span', { cls: 'karte ' + s }, pip(s)); return h('div', { cls: 'knopfreihe', style: { 'flex-wrap': 'nowrap' } }, pic(), button('mindestens einer', () => set(`Mit ${W[s]}`, (p, i) => has(p, i, n, 1)), { cls: 'klein' }), button('zweien', () => set(`Zweimal ${W[s]}`, (p, i) => has(p, i, n, 2)), { cls: 'klein' })); })));
  }

  // ---- Rechte Seite ----
  function drawRight() {
    if (!N || N.kind === 'chance') return;
    const [a, b] = N.players, act = acting(), cols = colors(), nm = (N.actions || []).map(x => actionName(x).replace(' % Pot', ' %')), P = N.players[side], s = strat(P);
    const sum = h('table', { cls: 'dicht' }, h('thead', h('tr', h('th', ''), h('th', { cls: 'r', title: 'Erwarteter Anteil am Pot' }, 'EV in bb'), h('th', { cls: 'r' }, 'Equity'), h('th', { cls: 'r', title: 'Wie viel der Equity wirklich gewonnen wird' }, 'EQR'), h('th', { cls: 'r', title: 'Kombinationen in der Range' }, 'Kombis'))), h('tbody', [a, b].map((x, i) => h('tr', { cls: 'klick', 'aria-selected': i === side ? 'true' : undefined, onclick: () => { side = i; draw(); } }, h('td', full(i)), h('td', { cls: 'r' }, h('b', num(x.ev, 2))), h('td', { cls: 'r' }, pct(x.eq, 1)), h('td', { cls: 'r' }, pct(eqr(x))), h('td', { cls: 'r' }, num(x.combos, 0))))));
    let rows = null;
    if (act) { const all = P.w.reduce((x, y) => x + y, 0) || 1; rows = actionRows(N.actions.map((x, i) => { let f = 0, e = 0, w = 0; P.w.forEach((y, k) => { const z = y * s[i][k]; f += z; if (P.e[i][k] !== null) { e += z * P.e[i][k]; w += z; } }); return { name: nm[i], color: cols[i], f: draft ? f / all : P.f[i], ev: w > 1e-6 ? e / w : null, tip: 'Klicken, um dieser Aktion zu folgen. EV ist der Schnitt der Hände, die so spielen.', click: () => goTo(join(path, 'a' + i)) }; }), { hover: i => m.spot(i) }); }
    const items = [['haende', 'Hände'], ['kategorien', 'Kategorien'], ['blocker', 'Blocker'], ['verlauf', 'Verlauf'], ...(act ? [['fest', 'Festlegen'], ['groessen', 'Größen']] : [])]; if (!items.some(x => x[0] === panel)) panel = 'haende';
    const body = h('div', { cls: 'fuellt rollt', style: { display: 'flex', 'flex-direction': 'column', gap: '.7rem' } }), rare = [a, b].map((x, i) => [i, x.share]).filter(x => x[1] < 0.005);
    clear(right, sum, rows, rare.length ? h('p', { cls: 'klein knapp-hinweis' }, `${rare.map(x => who[x[0]]).join(' und ')} ${rare.length > 1 ? 'kommen' : 'kommt'} in der Lösung fast nie hierher (${pct(rare[0][1], 2)} der Range). Die Antworten sind hier nur grob.`) : null, tabs(items, panel, v => { panel = v; drawRight(); right.querySelector('[aria-selected="true"][role="tab"]')?.focus(); }, 'Einzelheiten'), body);
    ({ haende: handPanel, kategorien: kindPanel, blocker: blockPanel, verlauf: curvePanel, fest: lockPanel, groessen: sizePanel })[panel](body, P, cols, nm);
  }
  function handPanel(body, P, cols) {
    const p = filtered(P), z = sel >= 0 ? Z[sel] : null, copy = button('Range übernehmen', takeRange, { cls: 'klein still', icon: 'copy' });
    if (z?.list.length) { body.append(h('div', { cls: 'titelzeile' }, h('h3', `${className(sel)}, EV ${num(z.v, 2)} bb`), h('span', { cls: 'rechts' }, copy)), comboCells(p, z.list, acting() ? N.actions : [], cols, N.pot)); if (wide() && body.scrollHeight > body.clientHeight + 1) body.lastChild.classList.add('knapp'); return; }
    body.append(h('div', { cls: 'titelzeile' }, h('p', { cls: 'leise' }, sel >= 0 ? `${className(sel)} ist hier nicht mehr in der Range.` : 'Klicke in der Matrix auf eine Hand, dann siehst du hier jede Farbkombination.'), h('span', { cls: 'rechts' }, copy)));
    // ohne Auswahl: die besten und schlechtesten Hände als Anhalt
    const l = Z.map((x, k) => ({ x, k })).filter(y => y.x?.full > 0.02 && y.x.v !== null).sort((x, y) => y.x.v - x.x.v), part = (t, list) => h('div', h('table', { cls: 'dicht' }, h('thead', h('tr', h('th', t), h('th', { cls: 'r' }, 'EV'), h('th', { cls: 'r' }, 'Equity'))), h('tbody', list.map(y => h('tr', { cls: 'klick', onclick: () => { sel = y.k; m.select(sel); drawRight(); } }, h('td', className(y.k)), h('td', { cls: 'r' }, num(y.x.v, 2)), h('td', { cls: 'r' }, pct(y.x.q)))))));
    if (!l.length) return; const two = h('div', { cls: 'zweispaltig' }, part('Höchster EV', l.slice(0, 22)), part('Niedrigster EV', l.slice(-22).reverse())), lists = [...two.querySelectorAll('tbody')]; body.append(two);
    for (let n = Math.min(22, l.length); n > 4 && (wide() ? body.scrollHeight > body.clientHeight + 1 : n > 8); n--) lists.forEach(t => t.lastChild.remove());
  }
  function takeRange(e) { // alles, was hier ankommt, oder nur die Hände einer Aktion
    const P = N.players[side], s = strat(P), cols = colors(), nm = names(), base = `${who[side]}, ${N.board.join('')}`, text = async f => { const w = Array(1326).fill(0); P.c.forEach((c, i) => { w[c] = Math.round(f(i) * 1000) / 1000; }); return (await post('range/format', { w })).text; };
    rangeMenu(e.currentTarget, `Range von ${who[side]}`, [{ name: 'Alles, was hier ankommt', label: base, text: () => text(i => P.w[i]) }, ...(acting() ? N.actions.map((a, k) => a.kind === 'fold' ? null : { name: nm[k], color: cols[k], label: `${base}, ${nm[k]}`, text: () => text(i => P.w[i] * s[k][i]) }).filter(Boolean) : [])]);
  }
  function kindPanel(body, P, cols, nm) { const c = categories({ ...P, s: strat(P) }, cols, nm, f => { filter = { name: f.name, test: (p, i) => p[f.key][i] === f.v }; draw(); }); if (c) { c.className = 'zweispaltig kategorien'; body.append(c); } }

  // Welche Karten in der eigenen Hand machen den Gegner schwächer oder stärker?
  async function blockPanel(body) {
    const act = acting(), bets = act ? N.actions.map((a, i) => ({ a, i })).filter(x => x.a.kind === 'bet' || x.a.kind === 'raise') : []; if (!bets.some(x => x.i === betAt)) betAt = -1;
    const here = path, mine = body; let opp = N.players[1 - side], val, text, mean = 0, all = 0;
    if (betAt >= 0) { const c = await node(join(path, 'a' + betAt)); if (here !== path || !mine.isConnected) return; const f = c.kind === 'action' ? c.actions.findIndex(a => a.kind === 'fold') : -1; if (f >= 0) { opp = c.players[1 - side]; val = i => opp.s[f][i]; text = [`Wie oft ${who[1 - side]} auf ${actionName(N.actions[betAt]).replace(' % Pot', ' %')} foldet, wenn du diese Karte hältst.`, 'foldet seltener', 'foldet öfter']; } }
    if (!val) { val = i => +(opp.q[i] !== null && opp.q[i] < 0.5); text = [`Anteil schwacher Hände bei ${who[1 - side]}, wenn du diese Karte hältst. Schwach heißt: weniger als 50 % Equity.`, 'Gegner stärker', 'Gegner schwächer']; }
    opp.c.forEach((_, i) => { all += opp.w[i]; mean += opp.w[i] * val(i); }); mean /= all || 1;
    const on = new Set(N.board.map(cardNo)), diff = Array(52).fill(null); for (let c = 0; c < 52; c++) { if (on.has(c)) continue; let w = 0, v = 0; opp.c.forEach((k, i) => { if (COMBO.a[k] === c || COMBO.b[k] === c) return; w += opp.w[i]; v += opp.w[i] * val(i); }); if (w > 0) diff[c] = 100 * (v / w - mean); }
    const top = Math.max(0.5, ...diff.filter(x => x !== null).map(Math.abs));
    clear(body, bets.length ? choice([[-1, 'Schwache Hände'], ...bets.map(x => [x.i, 'Fold auf ' + shortAction(x.a, N.pot)])], betAt, v => { betAt = v; drawRight(); }, 'Was zählt') : null, h('p', { cls: 'klein' }, text[0], ` Im Schnitt ${pct(mean, 1)}. Die Zahlen zeigen den Unterschied in Prozentpunkten.`),
      h('div', { cls: 'kartenraster' }, [...'shdc'].flatMap(s => [h('span', { cls: 'karte ' + s, style: { 'min-width': 0, width: '1.5rem', height: 'auto' } }, pip(s)), ...[...RANKS].map(r => { const d = diff[cardNo(r + s)]; return h('div', { cls: 'kz', title: d === null ? 'liegt auf dem Board' : `${r === 'T' ? '10' : r}: ${signed(d, 1)} Prozentpunkte`, style: d === null ? { opacity: 0.35 } : { background: `color-mix(in oklab, var(--mitte), var(--${d > 0 ? 'gut' : 'schlecht'}) ${Math.round(Math.min(1, Math.abs(d) / top) * 85)}%)` } }, h('b', r === 'T' ? '10' : r), d === null ? '' : signed(d, 1)); })])), heatLegend(text[1], text[2]));
  }
  function curvePanel(body) {
    const pts = p => { const key = curveKind === 'eq' ? 'q' : 'v', l = p.c.map((_, i) => [p[key][i], p.w[i]]).filter(x => x[0] !== null && x[1] > 0).sort((x, y) => x[0] - y[0]), t = l.reduce((s, x) => s + x[1], 0), out = []; let c = 0; l.forEach(([q, w]) => { c += w; const x = 100 * c / t; if (!out.length || x - out.at(-1)[0] > 0.7 || c === t) out.push([x, curveKind === 'eq' ? 100 * q : q]); }); return out; };
    const s = [{ name: full(0), color: 'oop', points: pts(N.players[0]) }, { name: full(1), color: 'ip', points: pts(N.players[1]) }];
    clear(body, h('div', { cls: 'titelzeile' }, choice([['eq', 'Equity'], ['ev', 'EV']], curveKind, v => { curveKind = v; drawRight(); }, 'Was zeigen'), h('span', { cls: 'rechts' }, legend(s))), lineChart({ series: s, xmin: 0, xmax: 100, ...(curveKind === 'eq' ? { ymin: 0, ymax: 100, unit: ' %' } : { unit: ' bb' }), title: 'Verlauf', fx: v => num(v, 0) + ' %', digits: curveKind === 'eq' ? 1 : 2 }), h('p', { cls: 'klein leise' }, 'Von der schwächsten Hand links bis zur stärksten rechts. Wo eine Linie höher liegt, ist diese Range dort stärker.'));
  }

  // ---- Strategie festlegen ----
  function lockPanel(body, p, cols, nm) {
    const A = N.actions.length; if (!draft || draft.path !== path) draft = null; const cur = () => draft ? draft.s : p.s, hit = (c, i) => (target !== 'hand' || COMBO.cls[c] === sel) && through(p, i);
    let target = sel >= 0 ? 'hand' : 'alle', typed = false; const boxes = N.actions.map(() => h('input', { type: 'text', inputmode: 'decimal', oninput: () => { typed = true; } }));
    const fillIn = () => { typed = false; let w = 0; const f = Array(A).fill(0); p.c.forEach((c, i) => { if (!hit(c, i)) return; w += p.w[i]; for (let a = 0; a < A; a++) f[a] += p.w[i] * cur()[a][i]; }); boxes.forEach((b, a) => { b.value = w ? num(100 * f[a] / w, 1, 0) : ''; }); };
    fillIn();
    const apply = () => { const v = boxes.map(b => Math.max(0, readNum(b.value) || 0)), t = v.reduce((x, y) => x + y, 0); if (!t) { toast('Mindestens eine Aktion braucht einen Anteil über 0.', 'fehler'); return false; } const s = cur().map(l => [...l]); p.c.forEach((c, i) => { if (!hit(c, i)) return; for (let a = 0; a < A; a++) s[a][i] = v[a] / t; }); draft = { path, s }; if (mode !== 'beides') mode = 'strategie'; draw(); return true; };
    clear(body, h('p', `Lege fest, wie ${who[N.player]} hier wirklich spielt, zum Beispiel so, wie du deine Gegner kennst. Danach wird neu gerechnet, und die andere Seite nutzt das aus. Anteile in Prozent.`),
      h('div', { cls: 'felder', style: { 'grid-template-columns': `repeat(${Math.min(A, 5)}, minmax(0, 1fr))` } }, N.actions.map((a, i) => h('label', { cls: 'feld' }, h('span', dot(cols[i]), ' ', shortAction(a, N.pot)), boxes[i]))),
      h('div', { cls: 'knopfreihe' }, sel >= 0 ? choice([['hand', className(sel)], ['alle', filter ? filter.name : 'Ganze Range']], target, v => { target = v; fillIn(); }, 'Gilt für') : h('span', { cls: 'klein leise' }, filter ? `Gilt für: ${filter.name}` : 'Gilt für die ganze Range. Für einzelne Hände erst in der Matrix klicken.'), button('Eintragen', apply, { cls: 'klein' })),
      h('div', { cls: 'knopfreihe' }, button('Festlegen und neu rechnen', async () => { if (typed && !apply()) return; await remember('Vor dem Festlegen'); await post('spot/lock', { path, c: p.c, s: cur() }); draft = null; again('continue'); }, { cls: 'haupt', icon: 'lock' }), draft ? button('Verwerfen', () => { draft = null; draw(); }, { cls: 'still' }) : null, N.locked ? button('Aufheben', async () => { await remember('Mit Festlegung'); await post('spot/unlock', { path }); again('continue'); }, { icon: 'lock-open' }) : null));
  }

  // ---- Andere Einsatzgrößen nur an dieser Stelle ----
  function sizePanel(body) {
    const put = N.put[N.player], opp = N.put[1 - N.player], left = N.stack[N.player], after = N.pot + opp - put, own = cfg.custom?.[N.hist], now = N.actions.filter(a => (a.kind === 'bet' || a.kind === 'raise') && !a.allin).map(a => num(a.pct, 0)), allin = N.actions.some(a => (a.kind === 'bet' || a.kind === 'raise') && a.allin);
    const line = h('input', { type: 'text', value: now.join(', '), placeholder: 'keine', 'aria-label': 'Größen in Prozent vom Pot' }), show = h('p', { cls: 'zahl leise' }); let jam = allin;
    const list = () => line.value.split(/[;,\s]+/).filter(Boolean).map(x => readNum(x.replace('%', ''))), to = p => Math.min(left + put, opp + p / 100 * after), say = () => { const l = list(), ok = l.every(x => x > 0); line.setAttribute('aria-invalid', String(!ok)); show.textContent = ok ? (l.length ? `Das sind ${l.map(x => bb(to(x), 1)).join(', ')}.` : 'Ohne eigene Größe bleibt nur Check oder Call.') : 'Trage Prozentzahlen ein, mehrere mit Komma.'; return ok; };
    line.addEventListener('input', say); say();
    const start = async c => { if (status.locks?.length && !await ask('Festgelegte Stellen gehen verloren', 'Mit anderen Größen wird der Baum neu gebaut. Was du festgelegt hast, musst du danach neu eintragen.', 'Trotzdem neu rechnen')) return; await remember('Vor der Änderung'); cfg = { ...cfg, custom: c }; store.set('spot', cfg); cache.clear(); seen = -1; await post('spot/start', { config: cfg }); loop(); };
    clear(body, h('p', `Gib ${who[N.player]} nur an dieser Stelle andere Einsätze, zum Beispiel die Größe, die in deiner Hand gespielt wurde.`), field(`Einsätze in Prozent vom Pot`, line), show, left > 0.01 ? check('All-in anbieten', jam, v => { jam = v; }) : null,
      h('div', { cls: 'knopfreihe' }, button('Übernehmen und neu rechnen', async () => { if (!say()) return; const t = [...new Set(list().map(x => Math.round(to(x) * 100) / 100))]; if (jam) t.push(Math.round((left + put) * 100) / 100); await start({ ...cfg.custom, [N.hist]: { replace: true, to: [...new Set(t)] } }); }, { cls: 'haupt', icon: 'play' }), own ? button('Standard nehmen', () => { const c = { ...cfg.custom }; delete c[N.hist]; return start(c); }, { icon: 'undo-2' }) : null));
  }

  // ---- Neue Karte: alle Möglichkeiten im Vergleich ----
  async function chance() {
    const key = seen + '|' + path, big = pane('buehne'); big.style.gridColumn = '2 / -1'; clear(blatt, left, big);
    const title = h('h2', N.street ? 'Welche River-Karte?' : 'Welche Turn-Karte?');
    const grid = (f, label) => h('div', { cls: 'runouts', role: 'group', 'aria-label': label }, [...'shdc'].flatMap(s => [...RANKS].map(r => r + s)).map(c => { const off = N.board.includes(c), x = off ? null : f(c); return h('button', { type: 'button', disabled: off, title: x?.title, 'aria-label': `${c} ${x?.title || ''}`, onclick: () => goTo(join(path, c)) }, card(c), x?.el || h('span')); }));
    if (status.running) { clear(big, h('div', { cls: 'titelzeile' }, title, h('span', { cls: 'leise' }, 'Den Vergleich aller Karten gibt es, wenn die Rechnung fertig ist.')), grid(() => null, 'Karten')); return; }
    if (runKey !== key) { clear(big, h('div', { cls: 'titelzeile' }, title), loading('Alle Karten werden verglichen')); const p = path; try { const r = await get('spot/runouts', { path }); if (!ctx.alive() || p !== path) return; runs = r; runKey = key; } catch (e) { fail(e); return; } }
    const by = new Map(runs.cards.map(c => [c.card, c])), drawGrid = () => {
      if (runMode === 'ip' && !runs.actions[1].length) runMode = 'oop'; const k = runMode === 'ip' ? 1 : 0, acts = runs.actions[k], cols = actionColors(acts, N.pot), nm = acts.map(a => shortAction(a, N.pot));
      const val = { ev0: c => c.ev[0], ev1: c => c.ev[1], eq0: c => 100 * c.eq[0] }[runMode], all = val ? runs.cards.map(val) : [], lo = Math.min(...all), hi = Math.max(...all), mean = val ? all.reduce((a, b) => a + b, 0) / all.length : acts.map((_, i) => runs.cards.reduce((s, x) => s + x.f[k][i], 0) / runs.cards.length);
      const cell = c => { const x = by.get(c); if (!x) return null; if (val) { const v = val(x), d = v - mean, t = Math.min(1, Math.abs(d) / Math.max(0.01, hi - mean, mean - lo)); return { title: `${num(v, 1)}, im Schnitt ${num(mean, 1)}`, el: h('span', { cls: 'wertfeld', style: { background: `color-mix(in oklab, var(--mitte), var(--${d > 0 ? 'gut' : 'schlecht'}) ${Math.round(t * 80)}%)` } }, num(v, 1)) }; } const f = x.f[k]; return { title: f.map((y, i) => `${nm[i]} ${pct(y)}`).join(', '), el: h('span', { cls: 'fuell' }, f.map((y, i) => y > 0.004 ? h('i', { cls: 'a-' + cols[i], style: { flex: `${y} 1 0` } }, y > 0.17 ? num(100 * y, 0) : '') : null)) }; };
      clear(big, h('div', { cls: 'titelzeile' }, title, h('span', { cls: 'rechts' }, choice([['oop', `${who[0]} setzt`, 'Was der erste Spieler auf jeder Karte macht'], ...(runs.actions[1].length ? [['ip', `${who[1]} nach Check`]] : []), ['ev0', 'EV ' + who[0]], ['ev1', 'EV ' + who[1]], ['eq0', 'Equity ' + who[0]]], runMode, v => { runMode = v; drawGrid(); }, 'Vergleich'))), grid(cell, 'Karten im Vergleich'), val ? heatLegend('schlechter als im Schnitt', 'besser') : h('div', { cls: 'legende' }, nm.map((t, i) => h('span', dot(cols[i]), `${t}, im Schnitt `, h('b', pct(mean[i]))))));
    };
    drawGrid();
  }

  clear(root, head('Solver', { tabs: bar(''), sub: cfg.name ? `${cfg.name}${cfg.rake ? `, Rake ${num(100 * cfg.rake, 1, 0)} %` : ''}` : null, right: [button('Spot ändern', () => { store.set('spot', cfg); go('solver/neu'); }, { icon: 'sliders-horizontal' }), button('Gespeicherte', load, { icon: 'folder-open' })] }), blatt);
  clear(middle, loading('Gleich erscheint die erste Näherung')); drawStat().catch(() => {}); loop();
  const key = e => { if (e.target.closest('input, textarea, select, dialog, .matrix, .diagramm') || e.ctrlKey || e.metaKey || e.altKey) return; if (e.key === 'Backspace' && path) { e.preventDefault(); goTo(path.split('.').slice(0, -1).join('.')); } else if (/^[1-9]$/.test(e.key) && N?.kind === 'action' && N.actions[e.key - 1]) goTo(join(path, 'a' + (e.key - 1))); };
  addEventListener('keydown', key); return () => { loopId++; removeEventListener('keydown', key); };
}
