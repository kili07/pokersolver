// Ranges malen: aus dem Kopf aufzeichnen, wie du eine Stelle spielst, dann mit der Lösung vergleichen.
import { h, clear, button, pane, num, pct, choice, store, loading, progress, post, fail } from './lib.js';
import { actionColors, actionRows, className, classCount, dot, table } from './cards.js';
import { matrix, paintable, strategyTip } from './matrix.js';
import { openBook, spotFields, settle, sayLine, called, POS, SITS, sitOk, foes } from './positions.js';
import { nextButton, dealerOf } from './practice.js';
import { judge } from './play.js';

export default async function (body, ctx, score) {
  const S = settle({ players: 6, depth: 100, hero: 'BTN', sit: 'open', opp: '', ...store.get('malen', {}) }); let run = 0, book = null, bookKey = '', N = null, P = null, mine = null, brush = 0, done = null, show = 'vergleich', to = 0;
  const fields = spotFields(S, () => load()), stage = pane('buehne'), side = pane(''); clear(body, h('div', { cls: 'blatt b-preflop' }, pane('', h('h2', 'Welche Stelle?'), fields.el, h('div', { cls: 'knopfreihe' }, button('Zufällige Stelle', () => random(), { icon: 'shuffle' }))), stage, side));
  const random = () => { const any = l => l[Math.floor(Math.random() * l.length)]; do { S.hero = any(POS[S.players]); S.sit = any(SITS.slice(0, 5))[0]; } while (!sitOk(S.players, S.hero, S.sit)); S.opp = any(foes(S.players, S.hero, S.sit)) || ''; fields.draw(); load(); };
  let colors = [], names = [], start = 0;
  const title = h('div', { cls: 'titelzeile' }), foot = h('div', { cls: 'titelzeile' });
  const m = matrix({ label: 'Deine Range', pick: () => {}, tip: k => !N ? null : done ? [strategyTip(k, { w: P.w[k], full: P.w[k], s: P.s.map(s => s[k]), e: P.e.map(e => e[k]) }, N.actions, colors, 0), h('div', `Du: ${names[mine[k]]}`, done.by[k]?.loss > 0.005 ? `, ${num(-done.by[k].loss, 2)} bb` : '')] : [h('h3', className(k)), names[mine[k]]] });
  paintable(m, k => { if (done || !N) return false; to = mine[k] === brush ? start : brush; }, k => { if (mine[k] !== to) { mine[k] = to; drawM(); drawSide(); } }, () => {});
  const live = k => P.w[k] > 0.02;
  const drawM = () => {
    const most = Math.max(0.001, ...P.w);
    m.draw(k => {
      if (!live(k)) return {}; const own = mine[k] === start && N.actions[start].kind === 'fold' ? [] : [[colors[mine[k]], 1]], sol = P.s.map((s, i) => [colors[i], s[k]]), x = done?.by[k];
      if (!done || show === 'deine') return { parts: own, mark: done && x?.verdict === 2 ? 'daneben' : '' };
      return { parts: sol, h: Math.min(1, P.w[k] / most), mark: show === 'vergleich' ? (x?.verdict === 2 ? 'daneben' : 'blass') : '' };
    }, k => live(k) ? names[mine[k]] : 'nicht in der Range');
  };
  const shares = pick => { const f = N.actions.map(() => 0); let all = 0; for (let k = 0; k < 169; k++) { const w = P.w[k] * classCount(k); all += w; pick(k).forEach((x, i) => { f[i] += w * x; }); } return f.map(x => x / all); };
  const drawSide = () => {
    const own = shares(k => N.actions.map((_, i) => +(mine[k] === i)));
    if (!done) { clear(side, h('div', { cls: 'stapel dicht' }, h('h2', sayLine(S)), h('p', { cls: 'leise' }, 'Wähle eine Aktion und male alle Hände an, die du so spielst. Der Rest bleibt ' + names[start] + '.')), actionRows(N.actions.map((a, i) => ({ name: names[i], color: colors[i], f: own[i], note: i === brush ? 'ausgewählt' : '', click: () => { brush = i; drawSide(); } })), { ev: false }), h('div', { cls: 'knopfreihe' }, button('Mit der Lösung vergleichen', compare, { cls: 'haupt', icon: 'check' }), button('Leeren', () => { mine.fill(start); drawM(); drawSide(); }, { icon: 'eraser' }))); side.append(table({ pot: N.pot, button: dealerOf(N.players), players: N.players.map((p, i) => ({ pos: p.pos, stack: p.stack - p.put, bet: p.bet, folded: p.folded, hero: i === N.player, turn: i === N.player, cards: p.folded ? null : ['?', '?'] })) })); side.querySelector('.knopf.haupt').dataset.weiter = 1; return; }
    const sol = shares(k => P.s.map(s => s[k])), bad = done.by.map((x, k) => ({ ...x, k })).filter(x => x.verdict === 2).sort((a, b) => b.cost - a.cost).slice(0, 12);
    clear(side, h('div', { cls: 'ergebnis ' + (done.right > 0.93 ? 'richtig' : done.right > 0.8 ? 'knapp' : 'falsch') }, h('div', { cls: 'titelzeile' }, h('b', { style: { 'font-size': '1.6rem' } }, pct(done.right)), h('span', 'der Hände richtig')), h('p', `Auf 100 Hände in dieser Lage verschenkst du ${num(100 * done.loss, 1)} bb.`)),
      h('table', h('thead', h('tr', h('th', 'Aktion'), h('th', { cls: 'r' }, 'Du'), h('th', { cls: 'r' }, 'Lösung'))), h('tbody', names.map((t, i) => h('tr', h('td', dot(colors[i]), ' ', t), h('td', { cls: 'r' }, pct(own[i], 1)), h('td', { cls: 'r' }, h('b', pct(sol[i], 1))))))),
      bad.length ? h('div', { cls: 'stapel dicht' }, h('h3', 'Teuerste Abweichungen'), h('p', bad.map((x, i) => [i ? ', ' : '', h('b', className(x.k)), ` (${num(-x.loss, 1)} bb)`]))) : null,
      h('div', { cls: 'knopfreihe' }, nextButton('Nächste Stelle', random), button('Noch einmal malen', () => { done = null; mine.fill(start); drawAll(); }, { icon: 'undo-2' })));
  };
  const drawAll = () => { clear(title, h('h2', done ? 'Dein Ergebnis' : 'Deine Range'), done ? h('span', { cls: 'rechts' }, choice([['vergleich', 'Vergleich', 'Falsche Hände sind umrandet, die Farben zeigen die Lösung'], ['loesung', 'Lösung'], ['deine', 'Deine']], show, v => { show = v; drawM(); }, 'Anzeige')) : null); clear(foot, h('div', { cls: 'legende' }, names.map((t, i) => h('span', dot(colors[i]), t)))); clear(stage, title, m.el, foot); drawM(); drawSide(); };
  const compare = () => {
    let all = 0, ok = 0, loss = 0; const by = Array(169).fill(null);
    for (let k = 0; k < 169; k++) { if (!live(k)) continue; const w = P.w[k] * classCount(k), d = judge({ street: 0, pot: N.pot, played: mine[k], options: N.actions.map((a, i) => ({ ...a, ev: P.e[i][k], f: P.s[i][k] })) }); all += w; if (d.verdict < 2) ok += w; const c = d.verdict ? d.loss : 0; loss += w * c; by[k] = { loss: d.loss, verdict: d.verdict, cost: w * c }; }
    done = { by, right: ok / all, loss: loss / all }; show = 'vergleich'; score.add({ verdict: done.right > 0.93 ? 0 : done.right > 0.8 ? 1 : 2, loss: done.loss });
    post('practice/note', { kind: 'ranges', group: SITS.find(x => x[0] === S.sit)[1], spot: sayLine(S), loss: done.loss, pot: N.pot, verdict: done.right > 0.93 ? 0 : done.right > 0.8 ? 1 : 2 }).catch(fail); drawAll();
  };
  async function load() {
    const id = ++run, alive = () => ctx.alive() && id === run; store.set('malen', S); done = null; N = null; clear(side); clear(stage, loading());
    try {
      const key = S.players + '/' + S.depth; if (bookKey !== key) { book = await openBook({ players: S.players, depth: S.depth }, s => { if (alive()) clear(stage, s ? progress('Diese Preflop-Lösung wird einmalig gerechnet', s.done, s.total) : loading()); }, alive); bookKey = key; }
      const r = await book.walk(S.hero, S.sit, S.opp); if (!alive()) return; if (!r) { clear(stage, h('p', { cls: 'leise' }, 'Diese Lage kommt in der Lösung nicht vor. Wähle eine andere.')); return; }
      N = r.node; P = N.players[N.player]; colors = actionColors(N.actions, N.pot); names = N.actions.map(a => called(a, N)); start = Math.max(0, N.actions.findIndex(a => a.kind === 'fold')); if (N.actions[start].kind !== 'fold') start = Math.max(0, N.actions.findIndex(a => a.kind === 'check')); mine = Array(169).fill(start); brush = Math.max(0, N.actions.findIndex(a => a.kind === 'raise')); drawAll();
    } catch (e) { if (alive() && !e.quiet) clear(stage, h('p', { cls: 'minus' }, e.message)); }
  }
  await load(); return () => { run++; };
}
