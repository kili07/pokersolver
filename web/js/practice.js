// Üben: eigene Fehler wiederholen, Preflop abfragen, Fortschritt. Spielen und Malen liegen in play.js und paint.js.
import { h, clear, get, post, button, head, pane, num, int, pct, select, field, check, tabs, loading, progress, withTable, plural, bb, moment, store, fail, day, sleep, figure, pagedRows, empty, fitted } from './lib.js';
import { hole, table, actionColors, actionName, cardNo, card, cards } from './cards.js';
import { verdictBox, optionRows, facts, rangeStage, tableLine } from './decision.js';
import { tableBefore, lineSoFar, isBlind, stateAt } from './replay.js';
import { lineChart } from './charts.js';
import { POS, DEPTHS, PLAYERS } from './positions.js';
import { go, poll } from './app.js';

export const comboOf = l => { const [a, b] = l.map(cardNo).sort((x, y) => x - y); return b * (b - 1) / 2 + a; };

// ---- Bausteine für alle Übungen ---------------------------------------------------
// Große Antwortknöpfe, auch mit den Zifferntasten. choose(i) darf warten.
export function answers(options, pot, call, choose) {
  const colors = actionColors(options, pot), box = h('div', { cls: 'antworten', role: 'group', 'aria-label': 'Deine Aktion' });
  return put(box, options.map((o, i) => h('button', { type: 'button', cls: 'antwort a-' + colors[i], 'data-n': i + 1, onclick: async e => { if (box.dataset.busy) return; const b = e.currentTarget; box.dataset.busy = 1; b.classList.add('genommen'); try { await choose(i, b); } catch (x) { fail(x); b.classList.remove('genommen'); delete box.dataset.busy; } } },
    h('span', actionName({ ...o, pct: undefined })), h('small', o.kind === 'call' ? bb(call) + ' zahlen' : o.kind === 'bet' && pot ? num(100 * o.to / pot, 0) + ' % vom Pot' : o.kind === 'fold' ? 'aufgeben' : o.kind === 'check' ? 'nichts setzen' : o.allin ? 'alles' : 'erhöhen'), h('span', { cls: 'taste', 'aria-hidden': 'true' }, i + 1))));
}
const put = (el, kids) => { el.append(...kids); return el; };
export const nextButton = (text, f) => { const b = button([text, h('span', { cls: 'taste', 'aria-hidden': 'true' }, 'Enter')], f, { cls: 'haupt' }); b.dataset.weiter = 1; return b; };
// Frage: großer Tisch mit Antworten, rechts die Nebenspalte
export const askView = (tab, text, options, side) => h('div', { cls: 'blatt b-uebung' }, pane('buehne', tab, h('p', { cls: 'frage' }, text), options), pane('', side));
// Auflösung: links Urteil und Möglichkeiten, rechts die Ranges
export function solved({ tab, line, d, combo, load, before, after }) {
  const st = rangeStage(load, { combo, pot: d.street ? d.pot : 0 });
  return h('div', { cls: 'blatt b-loesung' }, fitted(pane('', tab, line, before, verdictBox(d), optionRows(d, i => st.spot(i)), facts(d), h('div', { cls: 'knopfreihe' }, after))), st.el);
}
// Punktestand in der Kopfzeile
export function scoreboard() {
  const el = h('span', { cls: 'zahl', 'aria-live': 'polite' }); let n = 0, right = 0, lost = 0;
  return { el, add(d) { if (d.verdict > 2) return; n++; if (d.verdict === 0) right++; else lost += d.loss; clear(el, h('b', `${right} von ${n}`), ' richtig, ', h('b', num(lost / n, 2)), ' bb je Antwort verschenkt'); } };
}
// Nach richtigen Antworten gleich weiter: kurz zeigen, dann die nächste Frage
export const skips = () => store.get('weiter', false);
export const skipBox = () => check('Nach richtigen Antworten gleich weiter', skips(), v => store.set('weiter', v));
export async function flash(b) { b.classList.add('treffer'); await sleep(550); }
export const waitTable = (box, players, depth) => s => clear(box, pane('', s ? progress(`Die Preflop-Lösung für ${players === 2 ? 'Heads-up' : players + ' Spieler'} und ${num(depth, 0)} bb wird einmalig gerechnet`, s.done, s.total) : loading()));
export const dealerOf = l => l.findIndex(p => p.pos === 'BTN' || (l.length === 2 && p.pos === 'SB'));
const block = (title, ...kids) => h('div', { cls: 'stapel dicht' }, h('h3', title), kids);

// Tasten: Ziffer = Antwort, Enter = weiter
function keys(root) {
  const f = e => { if (e.target.closest?.('input, textarea, select, dialog, .matrix') || e.ctrlKey || e.metaKey || e.altKey || document.querySelector('dialog[open]')) return; const b = /^[1-9]$/.test(e.key) ? root.querySelector(`.antworten [data-n="${e.key}"]`) : e.key === 'Enter' && !e.target.closest?.('button, a, summary') ? root.querySelector('[data-weiter]') : null; if (b && !b.disabled) { e.preventDefault(); b.click(); } };
  addEventListener('keydown', f); return () => removeEventListener('keydown', f);
}

const TABS = [['', 'Eigene Fehler'], ['preflop', 'Preflop'], ['spiel', 'Hände spielen'], ['malen', 'Ranges malen'], ['loesung', 'Gegen die Lösung'], ['fortschritt', 'Fortschritt']];
export default async function (root, ctx) {
  const tab = ctx.seg[0] || ''; if (!TABS.some(t => t[0] === tab)) { go('ueben'); return; }
  const score = scoreboard(), body = h('div', { style: { display: 'grid', 'min-height': 0, 'min-width': 0 } });
  clear(root, head('Üben', { tabs: tabs(TABS, tab, v => go('ueben' + (v ? '/' + v : '')), 'Übungsart'), right: score.el }), body);
  const f = { '': mistakes, preflop: quiz, fortschritt: progressPage }[tab] || (tab === 'malen' ? (await import('./paint.js')).default : (await import('./play.js'))[tab === 'spiel' ? 'play' : 'against']);
  const off = keys(root), end = await f(body, ctx, score); return () => { off(); end?.(); };
}

// ---- Eigene Fehler --------------------------------------------------------------
async function mistakes(body, ctx, score) {
  let group = ctx.query.get('group') || '', lastId = '';
  const next = async () => {
    const [p, c] = await Promise.all([get('practice'), get('practice/next', { group, nicht: lastId })]); if (!ctx.alive()) return; poll();
    if (c.none) {
      if (group && !p.groups.some(g => g.group === group)) { group = ''; if (p.due) return next(); }
      clear(body, empty(p.cards ? 'Für heute fertig' : 'Noch keine Übungen', p.cards ? (group ? 'In dieser Lage ist gerade nichts fällig.' : `Die nächste Übung kommt am ${day(p.next)}. Was du richtig hattest, kommt in größeren Abständen wieder.`) : 'Aus jeder Fehlentscheidung in deinen Händen wird eine Übung. Importiere zuerst Hände.',
        p.cards ? button('Hände gegen den Solver spielen', () => go('ueben/spiel'), { cls: 'haupt' }) : button('Hände importieren', () => go(''), { cls: 'haupt' }), group ? button('Alle Lagen', () => { group = ''; next(); }) : null)); return;
    }
    lastId = c.id; const H = c.hand, d = c.decision, me = H.players[H.hero], my = hole(me.cards), pot = d.street ? d.pot : 0, call = Math.min(d.call, d.stack);
    const acts = H.acts.slice(0, c.index).filter(a => !isBlind(a)).map(a => ({ ...a, pos: H.players[a.p].pos })), tab = seen => tableBefore(H, c.index, seen);
    const side = [field('Lage', select([['', `Alle Lagen (${int(p.due)})`], ...p.groups.map(g => [g.group, `${g.group} (${int(g.due)})`])], group, v => { group = v; lastId = ''; next(); })), skipBox(),
      block('Bisher', acts.length ? lineSoFar(acts, H.board.slice(0, d.street ? d.street + 2 : 0), 0) : h('p', { cls: 'leise' }, 'Du bist als Erster dran.')), h('p', { cls: 'leise' }, d.spot + '.'),
      h('div', { cls: 'fuellt' }), h('p', { cls: 'klein leise' }, `Gespielt am ${moment(H.time)}, ${c.reps ? plural(c.reps, 'mal wiederholt', 'mal wiederholt') : 'noch nie wiederholt'}. ${int(p.solid)} von ${int(p.cards)} Übungen sitzen schon.`)];
    clear(body, askView(tab(0), d.call > 0 ? `${me.pos}, ${bb(call)} zu zahlen. Was machst du?` : `${me.pos}. Was machst du?`, answers(d.options, pot, call, async (i, b) => {
      const r = await post('practice/answer', { id: c.id, hand: c.handId, index: c.index, option: i }); if (!ctx.alive()) return; score.add(r.decision);
      if (skips() && r.decision.verdict === 0) { await flash(b); return next(); }
      const was = d.options[r.was];
      clear(body, solved({ tab: tab(), line: tableLine(my, stateAt(H, c.index, d.street).board, `Pot ${bb(d.pot)}`), d: r.decision, combo: comboOf(me.cards), load: () => get('hand/ranges', { id: c.handId, i: c.index }), before: was ? h('p', { cls: 'leise' }, 'In der echten Hand hast du ', h('b', actionName(was, { pot })), ' gespielt.') : null, after: [nextButton('Weiter', next), button('Ganze Hand ansehen', () => { location.hash = `#/hand/${c.handId}?i=${c.index}`; }, { icon: 'eye' })] }));
    }), side));
  };
  clear(body, pane('', loading())); await next();
}

// ---- Preflop abfragen --------------------------------------------------------------
const ASK = [[-1, 'Alles gemischt'], [0, 'Eröffnen'], [1, 'Gegen Raise'], [2, 'Gegen 3-Bet'], [3, 'Gegen 4-Bet und mehr'], [4, 'Gegen Limp']];
async function quiz(body, ctx, score) {
  const cfg = { players: 6, depth: 100, pos: [], situation: -1, ...store.get('quiz', {}) }; let run = 0, wait = 0;
  const changed = () => { store.set('quiz', cfg); clearTimeout(wait); wait = setTimeout(next, 250); };
  const posBox = h('div', { cls: 'knopfreihe', style: { gap: '.35rem' } }), drawPos = () => clear(posBox, POS[cfg.players].map(p => { const on = cfg.pos.includes(p); return button(p, () => { cfg.pos = on ? cfg.pos.filter(x => x !== p) : [...cfg.pos, p]; drawPos(); changed(); }, { cls: 'klein' + (on ? ' haupt' : ''), pressed: on }); }));
  drawPos();
  const form = h('div', { cls: 'stapel' }, h('div', { cls: 'zweispaltig', style: { gap: '.7rem' } }, field('Tisch', select(PLAYERS, cfg.players, v => { cfg.players = +v; cfg.pos = []; drawPos(); changed(); })), field('Stacks', select(DEPTHS, cfg.depth, v => { cfg.depth = +v; changed(); }))), field('Situation', select(ASK, cfg.situation, v => { cfg.situation = +v; changed(); })), h('div', { cls: 'feld' }, h('span', 'Positionen, ohne Auswahl alle'), posBox), skipBox());
  async function next() {
    const id = ++run, alive = () => ctx.alive() && id === run;
    let q; try { q = await withTable(() => post('quiz/next', cfg), waitTable(body, cfg.players, cfg.depth), alive); } catch (e) { if (alive()) clear(body, h('div', { cls: 'blatt b-uebung' }, pane('', h('p', e.message)), pane('', form))); return; }
    if (!alive()) return;
    const pot = q.players.reduce((s, p) => s + p.put, 0), top = Math.max(...q.players.map(p => p.put)), me = q.players[q.player], call = Math.min(top - me.put, me.stack), my = hole(q.cards);
    const tab = () => table({ pot, button: dealerOf(q.players), players: q.players.map((p, i) => ({ pos: p.pos, stack: p.stack, bet: p.put, folded: p.folded, hero: i === q.player, turn: i === q.player, cards: i === q.player ? my : p.folded ? null : ['?', '?'] })) });
    const line = q.line.length ? lineSoFar(q.line.map(a => ({ s: 0, pos: a.pos, a: a.kind, to: a.to, allin: a.allin }))) : null;
    clear(body, askView(tab(), q.line.some(l => l.kind !== 'fold') && call > 0.001 ? `${me.pos}, ${bb(call)} zu zahlen. Was machst du?` : `${me.pos}. Was machst du?`, answers(q.options, 0, call, async (i, b) => {
      const r = await withTable(() => post('quiz/answer', { ...cfg, path: q.path, combo: q.combo, option: i }), null, alive); if (!alive()) return; score.add(r.decision);
      if (skips() && r.decision.verdict === 0) { await flash(b); return next(); }
      clear(body, solved({ tab: tab(), line: tableLine(my, [], `${me.pos}, Pot ${bb(pot)}`), d: r.decision, combo: q.combo, load: async () => nodeRanges(r.node), after: [nextButton('Nächste Frage', next), button('In der Preflop-Tabelle ansehen', () => { location.hash = `#/preflop?spieler=${cfg.players}&tiefe=${cfg.depth}&weg=${q.path.join('.')}`; }, { icon: 'grid-3x3' })] }));
    }), [form, line && line.children.length ? block('Bisher', line) : null]));
  }
  clear(body, pane('', loading())); await next(); return () => { run++; clearTimeout(wait); };
}
// Knoten der Preflop-Lösung in die Form der Range-Ansicht bringen
export function nodeRanges(x) { return { classes: true, actions: x.actions || [], players: x.players.map((p, i) => ({ ...p, name: p.pos, hero: x.kind === 'action' && i === x.player })).filter(p => !p.folded && (p.hero || p.w.some(w => w < 0.999))).sort((a, b) => b.hero - a.hero) }; }

// ---- Fortschritt -----------------------------------------------------------------------
const KIND = { fehler: 'Eigene Fehler', preflop: 'Preflop', spiel: 'Hände spielen', ranges: 'Ranges malen', loesung: 'Gegen die Lösung' };
async function progressPage(body, ctx) {
  clear(body, pane('', loading())); const p = await get('practice'); if (!ctx.alive()) return;
  if (!p.days.length) { clear(body, empty('Noch keine Antworten', 'Hier siehst du, wie deine Trefferquote sich entwickelt. Beantworte zuerst ein paar Übungen.', button('Zu den Übungen', () => go('ueben'), { cls: 'haupt', icon: 'pencil-line' }))); return; }
  const total = p.days.reduce((s, d) => [s[0] + d[1], s[1] + d[2], s[2] + d[4]], [0, 0, 0]), name = d => new Date(d * 86400000).toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', timeZone: 'UTC' });
  const tab = pagedRows(p.kinds, { zh: 2.5, cols: [h('th', 'Übung'), h('th', 'Lage'), ...['Antworten', 'Richtig', 'Falsch', 'Verschenkt'].map((t, i) => h('th', { cls: 'r', title: i === 3 ? 'Big Blinds je Antwort' : undefined }, t))], row: k => h('tr', h('td', KIND[k.kind] || k.kind), h('td', k.group), h('td', { cls: 'r' }, int(k.n)), h('td', { cls: 'r' }, h('b', pct(k.right / k.n))), h('td', { cls: 'r' }, pct(k.wrong / k.n)), h('td', { cls: 'r' }, num(k.loss / k.n, 2) + ' bb')) });
  clear(body, h('div', { cls: 'blatt b-fortschritt' }, h('dl', { cls: 'kennzahlen' }, figure('Antworten in 60 Tagen', int(total[0])), figure('Richtig', pct(total[1] / total[0])), figure('Verschenkt je Antwort', num(total[2] / total[0], 2), 'bb'), figure('Eigene Fehler, die sitzen', int(p.solid), `von ${int(p.cards)}`, 'Übungen, die du so oft richtig hattest, dass sie erst nach drei Wochen oder später wiederkommen')),
    pane('', h('h2', 'Richtige Antworten in Prozent'), p.days.length > 1 ? lineChart({ title: 'Richtige Antworten je Tag', ymin: 0, ymax: 100, unit: ' %', fx: v => name(v), fy: (v, d) => num(v, d ?? 0), xticks: p.days.length <= 8 ? p.days.map(d => d[0]) : undefined, series: [{ name: 'Richtig', color: 'reihe1', points: p.days.map(d => [d[0], 100 * d[2] / d[1]]) }] }) : h('p', { cls: 'leise' }, 'Ab dem zweiten Übungstag siehst du hier den Verlauf.')), pane('eng', h('h2', 'Nach Lage'), tab.el)));
}
