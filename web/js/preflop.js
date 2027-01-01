// Preflop: große Tabelle nach Position und Situation, kleine Tabellen zum Vergleich, eigene Einstellungen.
import { h, clear, get, post, button, head, pane, num, pct, bb, tabs, choice, select, field, check, readNum, dialog, loading, progress, store, fail } from './lib.js';
import { actionColors, actionRows, className, classCount, dot } from './cards.js';
import { matrix, heatLegend, strategyTip, rangePreview } from './matrix.js';
import { POS, PLAYERS, SITS, settle, sitOk, foes, sayLine, openBook, called, tidy, spotFields, rangeMenu } from './positions.js';
import { flopSpot } from './spotsetup.js';
import { go } from './app.js';

const bar = v => tabs([['', 'Tabellen'], ['icm', 'ICM-Rechner']], v, x => go('preflop' + (x ? '/' + x : '')), 'Bereich');
export default async function (root, ctx) { return ctx.seg[0] === 'icm' ? (await import('./icm.js')).default(root, ctx, bar('icm')) : charts(root, ctx); }

// Aus der Zugfolge die Situation ablesen, damit die Auswahl links zur Tabelle passt
function situation(line, hero) {
  const l = line.filter(x => x.kind === 'raise' || x.kind === 'call'), r = l.filter(x => x.kind === 'raise'), c = l.length - r.length, who = r.map(x => x.pos);
  if (!l.length) return ['open', '']; if (!r.length && c === 1 && l[0].pos !== hero) return ['limp', l[0].pos]; if (c) return null;
  const a = who[0], b = who[1];
  if (who.length === 1 && a !== hero) return ['raise', a]; if (who.length === 2 && a === hero) return ['3bet', b];
  if (who.length === 3 && b === hero && who[2] === a) return ['4bet', a]; if (who.length === 4 && a === hero && who[2] === hero && who[3] === b) return ['5bet', b];
  return null;
}

async function charts(root, ctx) {
  const S = { players: 6, depth: 100, hero: 'BTN', sit: 'open', opp: '', own: null, ...store.get('preflop', {}), free: false }, q = ctx.query;
  if (q.get('spieler')) { S.players = +q.get('spieler'); S.own = null; } if (q.get('tiefe')) { S.depth = +q.get('tiefe'); S.own = null; }
  let first = q.get('weg') !== null && q.get('weg') !== '' ? q.get('weg').split('.').map(Number) : null, book = null, path = [], N = null, seat = 0, mode = 'strategie', sel = -1, run = 0, compare = 'opp', small = 0;
  const config = () => S.own ? { ...S.own } : { players: S.players, depth: S.depth }, only = () => S.own?.pushFold ? ['open', 'raise'] : S.own?.limp === false ? SITS.map(x => x[0]).filter(x => x !== 'limp') : undefined;
  const box = h('div'), trail = h('div', { cls: 'pfad trenn' }), middle = pane('buehne'), right = pane(''), header = h('div', { style: { display: 'contents' } });
  const m = matrix({ label: 'Startklassen', pick: k => { sel = sel === k ? -1 : k; m.select(sel); drawRight(); }, tip: k => tipOf(k) });
  const keep = () => store.set('preflop', { players: S.players, depth: S.depth, hero: S.hero, sit: S.sit, opp: S.opp, own: S.own });
  let fields = null;
  const drawFields = () => { S.only = only(); if (S.own) S.players = S.own.players; fields = spotFields(S, () => { keep(); S.players + '/' + S.depth === opened || S.own ? jump() : open(); }, { table: !S.own }); clear(box, fields.el); };
  const drawHead = () => clear(header, head('Preflop', { tabs: bar(''), sub: S.own ? describe(S.own) : null, right: [S.own ? button('Standardtabellen', () => { S.own = null; drawHead(); drawFields(); open(); }, { icon: 'arrow-left' }) : null, button(S.own ? 'Einstellungen ändern' : 'Eigene Einstellungen', () => settingsDialog(S.own || { players: S.players, depth: S.depth }, c => { S.own = c; drawHead(); drawFields(); open(); }), { icon: 'sliders-horizontal' })] }));

  let opened = '';
  async function open() {
    const mine = ++run, alive = () => ctx.alive() && mine === run; opened = S.players + '/' + S.depth; keep(); clear(trail); clear(right); clear(middle, loading('Preflop-Lösung wird geöffnet'));
    try {
      book = await openBook(config(), s => { if (s && alive()) clear(middle, progress('Diese Lösung wird einmalig gerechnet und danach gespeichert.', s.done, s.total), h('div', button('Abbrechen', async () => { run++; await post('preflop/stop'); clear(middle, h('p', 'Abgebrochen. Wähle links eine andere Tiefe oder rechne neu.'), h('div', button('Rechnen', open, { cls: 'haupt' }))); }, { cls: 'klein' }))); }, alive);
      if (!alive()) return; if (first) { const p = first; first = null; await show(p); } else await jump();
    } catch (e) { if (!e.quiet && alive()) clear(middle, h('p', { cls: 'minus' }, e.message)); }
  }
  // Zur gewählten Situation springen
  async function jump() {
    const mine = run; if (!book) return; settle(S);
    try { const r = await book.walk(S.hero, S.sit, S.opp); if (mine !== run || !ctx.alive()) return; if (!r) { N = null; clear(trail); clear(right); clear(middle, h('p', `${sayLine(S)}: Diese Lage gibt es mit diesen Einstellungen nicht.`), h('p', { cls: 'leise' }, 'Zum Beispiel wird bei kleinen Stacks gleich All-in gespielt, oder Limps sind ausgeschaltet.')); return; } await show(r.path); } catch (e) { fail(e); }
  }

  async function show(p) {
    const mine = run;
    try {
      const nodes = []; for (let i = 0; i <= p.length; i++) nodes.push(await book.node(p.slice(0, i))); if (!ctx.alive() || mine !== run) return;
      N = nodes.at(-1); path = p; history.replaceState(null, '', '#/preflop' + (path.length ? '?weg=' + path.join('.') : ''));
      if (N.kind === 'action') { const hero = N.players[N.player].pos, s = situation(N.line, hero); S.hero = hero; S.free = !s || !(!S.only || S.only.includes(s[0])); if (s) [S.sit, S.opp] = s; fields.draw(); keep(); seat = N.player; if (mode === 'range') mode = 'strategie'; }
      else { S.free = true; fields.draw(); seat = Math.max(0, N.players.findIndex(y => !y.folded)); }
      // Weg bis hierher, Folds in einer Zeile
      const rows = []; nodes.forEach((n, i) => {
        if (i === nodes.length - 1) return; const a = n.actions[p[i]], pos = n.players[n.player].pos, to = () => show(p.slice(0, i));
        if (a.kind === 'fold') { const l = rows.at(-1); if (l?.folds) l.folds.push([pos, to]); else rows.push({ folds: [[pos, to]] }); } else rows.push({ n, i, pos, to });
      });
      const END = { fold: 'Alle folden', flop: 'Flop', allin: 'All-in' }, acts = (n, w, next) => h('div', { cls: 'zuege2' }, n.actions.map((a, k) => { const c = actionColors(n.actions, n.pot)[k]; return h('button', { type: 'button', 'aria-pressed': String(next === k), onclick: () => show([...w, k]) }, dot(c), called(a, n)); }));
      clear(trail, rows.map(r => r.folds ? h('div', { cls: 'stelle folds leise klein' }, r.folds.map(([t, to], i) => [i ? ', ' : '', h('button', { type: 'button', cls: 'link', onclick: to, title: `Tabelle für ${t} ansehen` }, t)]), r.folds.length > 1 ? ' folden' : ' foldet') : h('div', { cls: 'stelle' }, h('button', { type: 'button', cls: 'wo', onclick: r.to, title: 'Diese Stelle ansehen' }, r.pos), acts(r.n, p.slice(0, r.i), p[r.i]))),
        N.kind === 'action' ? h('div', { cls: 'stelle jetzt' }, h('span', { cls: 'wo' }, N.players[N.player].pos), acts(N, p)) : h('div', { cls: 'stelle jetzt' }, h('span', { cls: 'wo' }, END[N.kind]), h('div', { cls: 'zuege2 zahl' }, `Pot ${bb(N.pot)}`)));
      trail.classList.remove('knapp', 'enger'); for (const c of ['knapp', 'enger']) if (trail.scrollHeight > trail.clientHeight + 2) trail.classList.add(c);
      draw();
    } catch (e) { if (p.length) return show([]); fail(e); }
  }

  const cols = () => actionColors(N.actions || [], N.pot), names = () => (N.actions || []).map(a => called(a, N)), mineNow = () => N.kind === 'action' && seat === N.player;
  const need = () => { const p = N.players[N.player], top = Math.max(...N.players.map(x => x.bet)); return Math.min(p.stack - p.put, top - p.bet); };
  const tipOf = k => { if (!N) return null; const P = N.players[seat], w = P.w[k]; if (!(w > 0.002)) return null; return mineNow() ? strategyTip(k, { w, full: w, s: P.s.map(s => s[k]), e: P.e.map(e => e[k]) }, N.actions, cols(), N.pot, w < 0.995 ? `zu ${pct(w)} hier in der Range` : null) : [h('h3', className(k)), `zu ${pct(w)} in der Range`]; };
  function draw() {
    const P = N.players[seat], mine = mineNow(), c = cols(), nm = names(), now = mine ? mode : 'range', most = Math.max(0.001, ...P.w), inHand = N.players.map((p, i) => ({ p, i })).filter(x => !x.p.folded && (x.p.w.some(y => y < 0.999) || x.i === seat || x.i === N.player));
    const evs = mine ? P.w.map((w, k) => w > 0.002 ? Math.max(...P.e.map(e => e[k])) : null) : [], hi = Math.max(0.5, ...evs.filter(x => x !== null));
    clear(middle, h('div', { cls: 'titelzeile' }, inHand.length > 1 ? choice(inHand.map(x => [x.i, x.p.pos, `Range von ${x.p.pos}`]), seat, v => { seat = v; draw(); }, 'Spieler') : h('h2', `${P.pos}${N.kind === 'action' ? ' ist dran' : ''}`), h('span', { cls: 'zahl leise' }, `Pot ${bb(N.pot)}${N.kind === 'action' && need() > 0.005 ? `, ${bb(need())} zu zahlen` : ''}`), h('span', { cls: 'rechts' }, choice([['strategie', 'Strategie', 'Wie oft jede Hand welche Aktion spielt'], ['ev', 'EV', 'Wert der besten Aktion in bb'], ['range', 'Range', 'Wie viel von jeder Hand hier noch dabei ist']].map(x => [...x, !mine && x[0] !== 'range']), now, v => { mode = v; draw(); }, 'Anzeige', 'eng'))), m.el,
      h('div', { cls: 'titelzeile' }, now === 'strategie' ? h('div', { cls: 'legende' }, nm.map((t, i) => h('span', { cls: 'spitze a-' + c[i], onpointerenter: () => m.spot(i), onpointerleave: () => m.spot(-1) }, dot(c[i]), t))) : now === 'ev' ? heatLegend('0 bb', num(hi, 1) + ' bb') : h('span', { cls: 'leise' }, `Range von ${P.pos}, in Prozent`), h('span', { cls: 'rechts' }, button('Range übernehmen', takeRange, { cls: 'klein still', icon: 'copy' }))));
    m.draw(k => {
      const w = P.w[k]; if (!(w > 0.002)) return {};
      if (now === 'strategie') return { parts: P.s.map((s, i) => [c[i], s[k]]), h: Math.min(1, w / most) };
      if (now === 'ev') return { heat: 0.5 + 0.5 * Math.sqrt(Math.max(0, evs[k]) / hi), sub: num(evs[k], evs[k] < 10 ? 1 : 0) };
      return { parts: [['call', 1]], h: Math.min(1, w), sub: w < 0.995 ? num(100 * w, 0) : '' };
    }, k => mine ? P.s.map((s, i) => `${nm[i]} ${pct(s[k])}`).join(', ') : pct(P.w[k]));
    m.select(sel); drawRight();
  }

  // Rechts: was die Range macht, die gewählte Hand und die Nachbartabellen
  const shrink = h('div', { cls: 'kleinkarten' }), title2 = h('div', { cls: 'titelzeile' });
  function drawRight() {
    if (!N) return; const P = N.players[seat], mine = mineNow(), c = cols(), nm = names();
    const say = N.kind === 'action' ? S.free ? `${N.players[N.player].pos} ist dran` : sayLine(S) : { fold: `${N.players.find(p => !p.folded)?.pos} gewinnt den Pot`, flop: 'Weiter zum Flop', allin: 'All-in, alle Karten kommen' }[N.kind];
    const mean = i => { let w = 0, e = 0; P.w.forEach((x, k) => { const y = x * P.s[i][k] * classCount(k); w += y; e += y * P.e[i][k]; }); return w > 1e-6 ? e / w : null; };
    const rows = mine ? actionRows(nm.map((t, i) => ({ name: t, color: c[i], f: P.f[i], ev: mean(i), tip: 'Klicken, um dieser Aktion zu folgen. EV ist der Schnitt der Hände, die so spielen.', click: () => show([...path, i]) })), { hover: i => m.spot(i) }) : h('p', { cls: 'zahl' }, `${P.pos} hat noch ${num(P.combos, 0)} Kombinationen, ${pct(P.combos / 1326, 1)} aller Hände.`);
    let hand = null;
    if (sel >= 0 && mine) { const best = Math.max(...P.e.map(e => e[sel])); hand = h('table', { cls: 'dicht' }, h('thead', h('tr', h('th', className(sel)), h('th', { cls: 'r' }, 'Anteil'), h('th', { cls: 'r' }, 'EV'), h('th', { cls: 'r', title: 'Abstand zur besten Aktion in bb' }, 'Verlust'))), h('tbody', P.e.map((e, i) => h('tr', h('td', dot(c[i]), ' ', nm[i]), h('td', { cls: 'r' }, pct(P.s[i][sel])), h('td', { cls: 'r' }, e[sel] >= best - 0.005 ? h('b', num(e[sel], 2)) : num(e[sel], 2)), h('td', { cls: 'r leise' }, best - e[sel] < 0.005 ? '' : num(best - e[sel], 2)))))); }
    else if (sel >= 0) hand = h('p', h('b', className(sel)), ` ist zu ${pct(P.w[sel])} in der Range.`);
    clear(right, h('div', { cls: 'titelzeile' }, h('h2', say), h('span', { cls: 'rechts leise' }, mine ? 'EV in bb' : '')), rows, hand || (mine ? h('p', { cls: 'klein leise' }, 'Klicke in der Matrix auf eine Hand, dann siehst du hier ihre Zahlen.') : null),
      N.prob < 0.002 ? h('p', { cls: 'klein knapp-hinweis' }, 'Dieser Ablauf kommt sehr selten vor. Die Zahlen sind hier ungenauer.') : null, N.kind === 'flop' ? flopBox() : null, N.kind === 'action' && !S.free ? [title2, h('div', { cls: 'fuellt' }, shrink)] : null);
    if (N.kind === 'action' && !S.free) neighbours();
  }
  let shownKey = '';
  async function neighbours() { // dieselbe Situation für andere Positionen oder gegen andere Gegner
    const by = S.sit === 'open' ? 'hero' : compare, list = by === 'hero' ? POS[S.players].filter(p => sitOk(S.players, p, S.sit) && (S.sit === 'open' || foes(S.players, p, S.sit).includes(S.opp))).map(p => [p, S.opp]) : foes(S.players, S.hero, S.sit).map(p => [S.hero, p]);
    clear(title2, h('h2', S.sit === 'open' ? 'Jede Position im Vergleich' : 'Zum Vergleich'), S.sit === 'open' ? null : h('span', { cls: 'rechts' }, choice([['opp', 'Andere Gegner'], ['hero', 'Andere Position']], compare, v => { compare = v; neighbours(); }, 'Vergleich', 'eng')));
    const key = [book.id, S.sit, by, by === 'hero' ? S.opp : S.hero].join(), press = () => [...shrink.children].forEach(b => b.setAttribute('aria-pressed', String(b.dataset.k === S.hero + S.opp))); if (key === shownKey && shrink.children.length) { press(); return; }
    const mine = ++small, l = (await Promise.all(list.map(async ([a, b]) => ({ a, b, r: await book.walk(a, S.sit, b) })))).filter(x => x.r); if (mine !== small || !ctx.alive()) return; shownKey = key;
    const n = l.length; shrink.style.gridTemplateColumns = `repeat(${n <= 5 ? Math.max(3, n) : Math.ceil(n / 2)}, minmax(0, 1fr))`;
    clear(shrink, l.map(({ a, b, r }) => { const nd = r.node, P = nd.players[nd.player], c = actionColors(nd.actions, nd.pot), f = nd.actions.findIndex(x => x.kind === 'fold'), most = Math.max(0.001, ...P.w); return h('button', { type: 'button', cls: 'kleinkarte', 'data-k': a + b, title: nd.actions.map((x, i) => `${called(x, nd)} ${pct(P.f[i], 1)}`).join(', '), onclick: () => show(r.path) }, rangePreview(null, a, k => P.w[k] > 0.002 ? { parts: P.s.map((s, i) => [c[i], i === f ? 0 : s[k]]), h: Math.min(1, P.w[k] / most) } : {}), h('span', h('b', by === 'hero' ? a : 'gegen ' + b), h('span', { cls: 'zahl leise' }, ` ${pct(f < 0 ? 1 : 1 - P.f[f])}`))); })); press();
  }
  function takeRange(e) { // ganze Range oder nur die Hände einer Aktion
    const P = N.players[seat], mine = mineNow(), c = cols(), nm = names(), base = N.kind === 'action' && mine && !S.free ? sayLine(S) : P.pos, text = async w => (await post('range/format', { cls: tidy(w) })).text;
    rangeMenu(e.currentTarget, `Range von ${P.pos}`, [{ name: 'Alles, was hier ankommt', label: base, text: () => text(P.w) }, ...(mine ? N.actions.map((a, i) => a.kind === 'fold' ? null : { name: nm[i], color: c[i], label: `${base}, ${nm[i]}`, text: () => text(P.w.map((w, k) => w * P.s[i][k])) }).filter(Boolean) : [])]);
  }
  function flopBox() {
    const two = N.players.filter(p => !p.folded);
    if (two.length !== 2) return h('p', `${two.length} Spieler sehen den Flop. Der genaue Solver rechnet ab dem Flop mit zwei Spielern.`);
    return h('div', { cls: 'stapel' }, h('p', `${two.map(p => p.pos).join(' gegen ')}, Pot ${bb(N.pot)}. Ab hier rechnet der Solver mit genau diesen Ranges weiter.`), h('div', { cls: 'zweispaltig' }, two.map(p => h('div', { cls: 'stapel dicht' }, h('h3', p.pos), rangePreview(p.w, p.pos)))), h('div', { cls: 'knopfreihe' }, button('Im Solver öffnen', async () => { const s = await flopSpot(N, S.own?.stacks ? '' : num(S.own?.depth ?? S.depth, 1, 0) + ' bb'); store.set('spot', { ...store.get('spot', {}), ...s }); go('solver/neu'); }, { cls: 'haupt', icon: 'cpu' })));
  }

  clear(root, header, h('div', { cls: 'blatt b-preflop' }, pane('', box, trail), middle, right)); drawHead(); drawFields(); await open();
}

export function describe(c) {
  const p = [c.pushFold ? 'Push oder Fold' : 'Eigene Einstellungen', c.players === 2 ? 'Heads-up' : c.players + ' Spieler', c.stacks ? 'Stacks ' + c.stacks.map(x => num(x, 1, 0)).join(', ') + ' bb' : num(c.depth, 1, 0) + ' bb'];
  if (c.ante) p.push('Ante ' + num(c.ante, 2, 0)); if (c.bbAnte) p.push('BB-Ante ' + num(c.bbAnte, 2, 0)); if (c.payouts?.length) p.push('ICM mit ' + c.payouts.length + ' Preisen'); return p.join(', ');
}

// Alle Einstellungen der Preflop-Rechnung, in drei Spalten
async function settingsDialog(start, done) {
  const set = (await get('settings')).review, c = { sb: 0.5, ante: 0, bbAnte: 0, rake: set.rake, cap: set.cap, open: set.open, openSb: set.openSb, iso: 3, threeIp: 3, threeOop: 4, fourIp: 2.2, fourOop: 2.5, jamBelow: 22, limp: true, pushFold: false, ...start }; let equal = !start.stacks, icm = !!start.payouts?.length;
  const box = h('div', { cls: 'stapel' }), say = h('p', { cls: 'minus klein', role: 'alert' });
  const number = (label, k, hint) => { const i = h('input', { type: 'text', inputmode: 'decimal', value: num(c[k], 2, 0) }); i.addEventListener('input', () => { const v = readNum(i.value); i.setAttribute('aria-invalid', String(!(v >= 0))); if (v >= 0) c[k] = v; }); return field(label, i, hint); };
  const list = (label, k, hint) => { const i = h('input', { type: 'text', value: (c[k] || []).map(x => num(x, 2, 0)).join('  ') }); i.addEventListener('input', () => { c[k] = i.value.split(/[\s;]+/).filter(Boolean).map(readNum); i.setAttribute('aria-invalid', String(c[k].some(x => !(x >= 0)))); }); return field(label, i, hint); };
  const PRE = { cash: ['Cash, 100 bb', { players: 6, depth: 100, rake: set.rake, cap: set.cap, open: set.open, openSb: set.openSb }], tief: ['Cash, 200 bb', { players: 6, depth: 200, rake: set.rake, cap: set.cap, open: set.open, openSb: set.openSb }], mtt: ['Turnier, 25 bb', { players: 8, depth: 25, bbAnte: 1, rake: 0, open: 2.1, openSb: 3 }], push: ['Push oder Fold, 10 bb', { players: 8, depth: 10, bbAnte: 1, rake: 0, pushFold: true, limp: false }], hu: ['Heads-up, 25 bb', { players: 2, depth: 25, ante: 0, rake: 0, open: 2, openSb: 2 }], sng: ['Sit and Go, 4 übrig', { players: 4, depth: 10, rake: 0, pushFold: true, limp: false, payouts: [50, 30, 20] }] };
  const preset = v => { Object.assign(c, { stacks: undefined, payouts: undefined, others: undefined, ante: 0, bbAnte: 0, pushFold: false, limp: true }, v); equal = true; icm = !!v.payouts; draw(); };
  const pair = (...k) => h('div', { cls: 'zweispaltig', style: { gap: '.7rem' } }, k);
  const draw = () => {
    const pos = POS[c.players]; if (!equal && c.stacks?.length !== pos.length) c.stacks = pos.map(() => c.depth);
    clear(box, h('div', { cls: 'leiste' }, h('span', { cls: 'leise' }, 'Vorlage'), h('div', { cls: 'knopfreihe', style: { gap: '.35rem' } }, Object.values(PRE).map(([t, v]) => button(t, () => preset(v), { cls: 'klein' })))),
      h('div', { cls: 'dreispaltig' },
        h('div', { cls: 'stapel' }, h('h3', 'Tisch'), pair(field('Spieler', select(PLAYERS, c.players, v => { c.players = +v; draw(); })), equal ? number('Stacks in bb', 'depth') : h('div')), pair(number('Small Blind in bb', 'sb'), number('BB-Ante in bb', 'bbAnte')), pair(number('Ante je Spieler', 'ante'), h('div')), check('Jeder hat einen anderen Stack', !equal, v => { equal = !v; c.stacks = equal ? undefined : pos.map(() => c.depth); draw(); }),
          equal ? null : h('div', { cls: 'felder', style: { 'grid-template-columns': 'repeat(4, minmax(0, 1fr))', gap: '.5rem' } }, pos.map((p, i) => { const inp = h('input', { type: 'text', inputmode: 'decimal', value: num(c.stacks[i], 1, 0) }); inp.addEventListener('input', () => { const v = readNum(inp.value); inp.setAttribute('aria-invalid', String(!(v > 0))); c.stacks[i] = v; }); return field(p, inp); }))),
        h('div', { cls: 'stapel' }, h('h3', 'Spielweise'), check('Nur All-in oder Fold', c.pushFold, v => { c.pushFold = v; draw(); }), c.pushFold ? null : [check('Limps erlauben', c.limp, v => { c.limp = v; }), pair(number('Eröffnung in bb', 'open'), number('Im SB in bb', 'openSb')), pair(number('Gegen Limps in bb', 'iso'), number('All-in immer bis bb', 'jamBelow')), pair(number('3-Bet in Position', 'threeIp', 'mal der Raise'), number('3-Bet ohne Position', 'threeOop', 'mal der Raise')), pair(number('4-Bet in Position', 'fourIp', 'mal die 3-Bet'), number('4-Bet ohne Position', 'fourOop', 'mal die 3-Bet'))]),
        h('div', { cls: 'stapel' }, h('h3', 'Rake oder Preisgeld'), check('Turnier mit Preisgeldern (ICM)', icm, v => { icm = v; if (v) c.payouts ||= [50, 30, 20]; draw(); }), icm ? [list('Preisgelder', 'payouts', 'vom ersten Platz an, mit Leerzeichen getrennt'), list('Stacks an anderen Tischen', 'others', 'in bb, kann leer bleiben')] : c.pushFold ? h('p', { cls: 'klein leise' }, 'Bei All-in oder Fold wird ohne Rake gerechnet.') : pair(number('Rake in Prozent', 'rake'), number('Höchstens in bb', 'cap', '0 = ohne Grenze')))));
  };
  draw();
  const apply = () => {
    const out = { ...c }; if (equal) delete out.stacks; if (!icm) { delete out.payouts; delete out.others; } if (!out.others?.length) delete out.others;
    const bad = (out.stacks || [out.depth]).some(x => !(x >= 1)) || out.payouts?.some(x => !(x >= 0)) || out.others?.some(x => !(x >= 0)); if (bad) { say.textContent = 'Bitte prüfe die Stacks und Preisgelder.'; return; }
    d.close(); done(out);
  };
  const d = dialog('Eigene Einstellungen', h('div', { cls: 'stapel' }, box, h('div', { cls: 'leiste' }, button('Übernehmen und rechnen', apply, { cls: 'haupt' }), button('Abbrechen', () => d.close(), { cls: 'still' }), say)), { width: '66rem' });
}
