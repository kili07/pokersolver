// Spot einrichten: zwei große Ranges, Board, Pot und Einsatzgrößen. Wird vom Solver und vom Flop-Report benutzt.
import { h, clear, get, post, button, num, int, size, select, field, readNum, debounce, fail, toast, dialog, withTable, progress, loading, store, ask, moment, choice, pane, pagedRows, icon } from './lib.js';
import { cards, split, pickCards, cardOf } from './cards.js';
import { rangeEditor } from './matrix.js';
import { POS, DEPTHS, PLAYERS, preflopButton, tidy } from './positions.js';

const STREETS = ['Flop', 'Turn', 'River'];
const same = (bet, raise) => Array.from({ length: 3 }, () => [[bet, raise, '='], [bet, raise, '=']]);
const three = (...rows) => rows.map(([bet, raise, donk]) => [[bet, raise, donk || ''], [bet, raise, '']]);
export const SIZES = { // vom kleinsten zum größten Baum
  schnell: { name: 'Eine Größe, am schnellsten', sizes: three(['50', '60'], ['66', '60'], ['75', '60']) },
  standard: { name: 'Standard, zwei am Flop', sizes: three(['33, 75', '60'], ['75', '60'], ['75', '60']) },
  fein: { name: 'Immer zwei Größen', sizes: three(['33, 75', '60'], ['50, 100', '60'], ['50, 100', '60', '=']) },
  viel: { name: 'Viele Größen', sizes: three(['25, 50, 100', '50, 100', '33'], ['33, 75, 125', '60', '33'], ['33, 75, 125', '60', '=']) },
  geo: { name: 'Geometrisch bis All-in', sizes: same('e', '60') },
};
// Die größte Vorlage, die in den freien Speicher passt
export async function fittingSizes(cfg) {
  for (const k of ['viel', 'fein', 'standard', 'schnell']) { const e = await post('spot/estimate', { config: { ...cfg, sizes: SIZES[k].sizes } }); if (e.bytes + 25e7 <= e.free) return k; }
  return null;
}
export const DEFAULT = {
  name: 'BB gegen BTN, Raise-Pot, 100 bb', board: 'Ks7h2d', pot: 5.5, stack: 97.5, rake: 0, cap: 0,
  oop: '77:0.95,66,55-44:0.95,33,22:0.95,ATs-A6s,A5s-A4s:0.85,A3s-A2s:0.95,KJs-K9s,K8s-K6s:0.95,K5s:0.9,K4s:0.8,K3s:0.9,K2s:0.65,Q9s+,Q8s-Q6s:0.95,Q5s:0.85,Q4s:0.8,Q3s:0.85,Q2s:0.7,JTs:0.95,J9s,J8s-J7s:0.9,J6s:0.5,J5s:0.4,J4s:0.3,T7s+:0.95,T6s:0.9,98s:0.95,97s,96s:0.95,95s:0.3,87s:0.7,86s:0.85,85s:0.75,76s:0.45,75s:0.85,74s:0.7,65s:0.2,64s:0.85,54s:0.3,53s:0.85,43s:0.85,42s:0.2,32s:0.65,AJo:0.9,ATo-A6o,A5o:0.95,A4o:0.9,A3o:0.95,A2o:0.6,KQo:0.55,KJo-K9o:0.95,QTo+:0.95,Q9o:0.65,JTo:0.7,J9o:0.45,T9o:0.55', // BB geht mit, aus der eigenen Preflop-Lösung
  ip: '33+,22:0.2,A2s+,K2s+,Q3s+,Q2s:0.9,J6s+,J5s:0.6,T7s+,T6s:0.95,96s+,86s+,76s,75s:0.95,65s,54s:0.75,A2o+,K9o+,K8o:0.55,Q9o+,J9o+,T9o', // BTN eröffnet auf 2,5 bb
  sizes: SIZES.standard.sizes, addAllin: 1.5, forceAllin: 0.15, merge: 0.1, maxBets: 0, target: 0.5, maxIter: 1000, custom: {},
};
export function complete(c) { // fehlende Größen ergänzen, gespielte Größen behalten
  const s = structuredClone(SIZES.standard.sizes), used = c.sizes || [];
  for (let a = 0; a < 3; a++) for (let p = 0; p < 2; p++) for (let k = 0; k < 3; k++) { const u = used[a]?.[p]?.[k]; if (u) s[a][p][k] = k < 2 && !s[a][p][k].split(/,\s*/).includes(u) && c.from ? s[a][p][k] + ', ' + u : c.from ? s[a][p][k] : u; }
  return { ...structuredClone(DEFAULT), ...c, sizes: c.sizes && !c.from ? c.sizes : s, addAllin: c.from ? 1.5 : c.addAllin ?? 1.5, target: c.from ? 0.5 : c.target ?? 0.5, custom: c.custom || {} };
}
// Namen der Seiten: aus "BB gegen BTN, ..." werden BB und BTN, sonst OOP und IP
export const sides = cfg => { const m = /^(\w{2,4}) gegen (\w{2,4})\b/.exec(cfg.name || ''); return m ? [m[1], m[2]] : ['OOP', 'IP']; };

// Ranges aus einer Preflop-Lösung holen: wer raist, wer mitgeht
export async function preflopSpot({ players, depth, raiser, caller, pot }, show, alive) {
  const open = await withTable(async () => { const r = await post('preflop/open', { config: { players, depth } }); return r.ready ? r : { pending: true }; }, show, alive);
  let path = [], x = await get('preflop/node', { id: open.id, path: '' }); let raises = 0; const want = { limp: 0, srp: 1, '3bet': 2, '4bet': 3 }[pot];
  for (let k = 0; k < 40 && x.kind === 'action'; k++) {
    const pos = x.players[x.player].pos, find = kind => x.actions.findIndex(a => a.kind === kind && !a.allin); let a = -1;
    if (pos === raiser) a = raises < want && (raises === 0 || raises === 2) ? find('raise') : x.actions.findIndex(y => y.kind === 'call' || y.kind === 'check');
    else if (pos === caller) a = raises === 1 && want >= 2 ? find('raise') : x.actions.findIndex(y => y.kind === 'call' || y.kind === 'check');
    else a = find('fold') >= 0 ? find('fold') : find('check');
    if (a < 0) throw new Error('Diese Linie kommt in der Preflop-Lösung nicht vor.');
    if (x.actions[a].kind === 'raise') raises++;
    path.push(a); x = await get('preflop/node', { id: open.id, path: path.join('.') });
  }
  if (x.kind !== 'flop') throw new Error('Diese Linie endet vor dem Flop.');
  return flopSpot(x, `${{ limp: 'Limp-Pot', srp: 'Raise-Pot', '3bet': '3-Bet-Pot', '4bet': '4-Bet-Pot' }[pot]}, ${depth} bb`);
}
// Aus einem Flop-Knoten der Preflop-Lösung wird ein Spot für den genauen Solver
export async function flopSpot(x, name) {
  const n = x.players.length, turn = i => n === 2 ? 1 - i : (i + 2) % n, two = x.players.map((p, i) => ({ ...p, i })).filter(p => !p.folded).sort((a, b) => turn(a.i) - turn(b.i));
  if (two.length !== 2) throw new Error('Am Flop wären mehr als zwei Spieler.');
  if (two.some(p => p.combos < 0.5)) throw new Error('Diese Linie spielt der Solver so gut wie nie, die Ranges wären leer.');
  const text = await Promise.all(two.map(async p => (await post('range/format', { cls: tidy(p.w) })).text));
  return { oop: text[0], ip: text[1], pot: +x.pot.toFixed(2), stack: +Math.min(...two.map(p => p.stack - p.put)).toFixed(2), name: `${two[0].pos} gegen ${two[1].pos}${name ? ', ' + name : ''}`, custom: {} };
}

// Streifen oben: Tisch, Stacks, Pot, wer raist, wer mitgeht. Jede Änderung lädt beide Ranges.
function presetBar(ctx, done) {
  const c = { players: 6, depth: 100, raiser: 'BTN', caller: 'BB', pot: 'srp', ...store.get('vorlage', {}) }, el = h('div', { cls: 'leistenplatz' }), say = h('span', { cls: 'klein leise', 'aria-live': 'polite', style: { 'min-width': 0, overflow: 'hidden', 'text-overflow': 'ellipsis', 'white-space': 'nowrap' } }); let run = 0;
  const A = { srp: ['raist', 'callt'], '3bet': ['raist und callt', '3-bettet'], '4bet': ['raist und 4-bettet', '3-bettet und callt'], limp: ['limpt', 'checkt'] };
  const load = async () => {
    const mine = ++run, alive = () => ctx.alive() && mine === run; store.set('vorlage', c); clear(say, h('span', { cls: 'dreht' }), ' Ranges werden geladen');
    try { const r = await preflopSpot(c, s => { if (s && alive()) clear(say, h('span', { cls: 'dreht' }), ` Wird einmalig gerechnet, ${int(s.done)} von ${int(s.total)}`); }, alive); if (alive()) { clear(say, 'Aus der Preflop-Lösung geladen'); done(r); } } catch (e) { if (!e.quiet && alive()) clear(say, h('span', { cls: 'minus' }, e.message)); }
  };
  const draw = () => {
    const p = POS[c.players]; if (!p.includes(c.raiser)) c.raiser = p.at(-3) || p[0]; if (!p.includes(c.caller) || c.caller === c.raiser) c.caller = p.at(-1) === c.raiser ? p[0] : p.at(-1);
    const set = (k, v) => { c[k] = v; draw(); load(); }, [r, k] = A[c.pot];
    clear(el, h('b', 'Ranges nach Position'), select(PLAYERS, c.players, v => set('players', +v), { 'aria-label': 'Tisch' }), select(DEPTHS, c.depth, v => set('depth', +v), { 'aria-label': 'Stacks' }), select([['srp', 'Raise-Pot'], ['3bet', '3-Bet-Pot'], ['4bet', '4-Bet-Pot'], ['limp', 'Limp-Pot']], c.pot, v => set('pot', v), { 'aria-label': 'Pot' }), select(p.filter(x => x !== 'BB' || c.pot !== 'limp').map(x => [x, `${x} ${r}`]), c.raiser, v => set('raiser', v), { 'aria-label': 'Wer raist' }), select(p.filter(x => x !== c.raiser).map(x => [x, `${x} ${k}`]), c.caller, v => set('caller', v), { 'aria-label': 'Wer mitgeht' }), button('', load, { icon: 'refresh-cw', cls: 'still klein nur-icon', label: 'Ranges noch einmal laden' }), say);
  };
  draw(); return el;
}

// Formular. onstart(config) startet die Rechnung. noBoard und extra: für den Flop-Report
export function setupForm(cfg, { ctx, startLabel = 'Rechnen', onstart, extra, noBoard }) {
  cfg = complete(cfg); const save = () => store.set('spot', cfg), inputs = {}; let bad = false;
  const numberField = (label, k, hint, min = 0) => { const i = h('input', { type: 'text', inputmode: 'decimal', value: num(cfg[k], 3, 0).replace('\u2212', '-') }); i.addEventListener('input', () => { const v = readNum(i.value), ok = v >= min; i.setAttribute('aria-invalid', String(!ok)); if (ok) { cfg[k] = v; changed(); } }); inputs[k] = i; return field(label, i, hint); };
  const est = h('div', { cls: 'stapel dicht', 'aria-live': 'polite' }), spr = h('p', { cls: 'klein leise zahl' });
  const estimate = debounce(async () => {
    if (!ctx.alive()) return;
    try {
      const e = await post('spot/estimate', { config: cfg }); bad = e.bytes + 25e7 > e.free;
      clear(est, h('div', { title: `${int(e.nodes)} Entscheidungsstellen, ${int(e.hands0)} gegen ${int(e.hands1)} Hände` }, h('progress', { max: e.free, value: e.bytes, 'aria-label': 'Arbeitsspeicher', style: bad ? { background: 'var(--falsch)' } : {} }), h('p', { cls: 'klein zahl', style: { 'margin-top': '.3rem' } }, h('span', { cls: bad ? 'minus' : 'leise' }, `Braucht ${size(e.bytes)} von ${size(e.free)} freiem Arbeitsspeicher`))), bad ? h('div', { cls: 'knopfreihe' }, button('Passende Größen nehmen', fit, { cls: 'klein' })) : null);
    } catch (e) { bad = true; clear(est, h('p', { cls: 'minus klein' }, e.message)); }
  }, 350);
  const changed = () => { save(); spr.textContent = `Stack ist das ${num(cfg.stack / cfg.pot, 1)}-Fache vom Pot`; if (!noBoard) estimate(); };
  const takeSizes = k => { cfg.sizes = structuredClone(SIZES[k].sizes); cfg.custom = {}; drawSizes(); changed(); };
  const fit = async () => { try { const k = await fittingSizes(cfg); if (k) { takeSizes(k); toast(`Größen: ${SIZES[k].name}`); } else toast('Auch die kleinste Vorlage passt nicht in den Speicher. Nimm engere Ranges oder starte am Turn.', 'fehler'); } catch (e) { fail(e); } };

  // Board
  const boardBox = h('button', { type: 'button', cls: 'brett', 'aria-label': 'Board wählen', title: 'Karten wählen', onclick: async () => { const l = await pickCards('Board wählen, drei bis fünf Karten', split(cfg.board), 5, [], 3); if (l) setBoard(l); } }), boardText = h('input', { type: 'text', value: cfg.board, 'aria-label': 'Board als Text', spellcheck: 'false', title: 'Zum Beispiel Ks7h2d. s ist Pik, h Herz, d Karo, c Kreuz.' });
  const drawBoard = () => clear(boardBox, cards([...split(cfg.board), ...Array(Math.max(0, 3 - split(cfg.board).length)).fill(null)], 'gross'));
  const setBoard = l => { cfg.board = l.join(''); boardText.value = cfg.board; boardText.removeAttribute('aria-invalid'); drawBoard(); drawSizes(); changed(); };
  boardText.addEventListener('input', () => { const l = boardText.value.replace(/10/g, 'T').match(/[2-9TJQKA][cdhs]/gi) || [], v = l.map(x => x[0].toUpperCase() + x[1].toLowerCase()), ok = v.length >= 3 && v.length <= 5 && new Set(v).size === v.length; boardText.setAttribute('aria-invalid', String(!ok)); if (ok) { cfg.board = v.join(''); drawBoard(); drawSizes(); changed(); } });
  const random = () => { const n = Math.max(3, split(cfg.board).length), l = new Set(); while (l.size < n) l.add(cardOf(Math.floor(Math.random() * 52))); setBoard([...l]); };

  // Größen: kurze Übersicht, die Einzelheiten im Dialog
  const sizeBox = h('div'), sizeSel = h('div'), names = () => sides(cfg);
  const drawSizes = () => {
    const from = noBoard ? 0 : Math.max(0, split(cfg.board).length - 3), key = Object.keys(SIZES).find(k => JSON.stringify(SIZES[k].sizes) === JSON.stringify(cfg.sizes)) || '', [a, b] = names(), nice = t => t.replace(/\be\b/g, 'geometrisch').replace(/\ba\b/g, 'All-in') || 'nur Check';
    clear(sizeSel, select([...(key ? [] : [['', 'Eigene Größen']]), ...Object.entries(SIZES).map(([k, v]) => [k, v.name])], key, v => { if (v) takeSizes(v); }, { 'aria-label': 'Vorlage für Einsatzgrößen' }));
    const cell = (s, p) => h('td', { title: `Bet ${nice(cfg.sizes[s][p][0])}, Raise ${nice(cfg.sizes[s][p][1])}${p === 0 && cfg.sizes[s][p][2] ? `, Donk-Bet ${cfg.sizes[s][p][2] === '=' ? 'wie Bet' : cfg.sizes[s][p][2]}` : ''}, in Prozent vom Pot` }, nice(cfg.sizes[s][p][0]));
    clear(sizeBox, h('table', { cls: 'dicht' }, h('thead', h('tr', h('th', 'Bet in %'), h('th', a), h('th', b))), h('tbody', STREETS.map((t, s) => s < from ? null : h('tr', h('td', { cls: 'leise' }, t), cell(s, 0), cell(s, 1))))), Object.keys(cfg.custom || {}).length ? h('p', { cls: 'klein leise' }, `Dazu eigene Größen an ${Object.keys(cfg.custom).length === 1 ? 'einer Stelle' : Object.keys(cfg.custom).length + ' Stellen'}. `, h('button', { type: 'button', cls: 'link', onclick: () => { cfg.custom = {}; drawSizes(); changed(); } }, 'Entfernen')) : null);
  };
  const details = () => {
    const from = noBoard ? 0 : Math.max(0, split(cfg.board).length - 3), [a, b] = names(), word = ['Bet', 'Raise', 'Donk-Bet'];
    const cell = (s, p, k) => { const i = h('input', { type: 'text', value: cfg.sizes[s][p][k] === '=' ? 'wie Bet' : cfg.sizes[s][p][k], placeholder: 'keine', 'aria-label': `${STREETS[s]}, ${[a, b][p]}, ${word[k]}`, onchange: () => { const v = i.value.trim(); cfg.sizes[s][p][k] = k === 2 && /^wie/i.test(v) ? '=' : v.replace(/%/g, ''); drawSizes(); changed(); } }); return h('td', i); };
    const rake = h('input', { type: 'text', inputmode: 'decimal', value: num(100 * cfg.rake, 2, 0), oninput: () => { const v = readNum(rake.value), ok = v >= 0 && v <= 20; rake.setAttribute('aria-invalid', String(!ok)); if (ok) { cfg.rake = v / 100; changed(); } } });
    dialog('Einsatzgrößen und Feineinstellung', h('div', { cls: 'stapel' }, h('table', { cls: 'groessen' }, h('thead', h('tr', h('th', ''), word.map(t => h('th', `${a} ${t}`)), word.slice(0, 2).map(t => h('th', `${b} ${t}`)))), h('tbody', STREETS.map((t, s) => s < from ? null : h('tr', h('th', t), cell(s, 0, 0), cell(s, 0, 1), cell(s, 0, 2), cell(s, 1, 0), cell(s, 1, 1))))),
      h('p', { cls: 'klein leise' }, 'Zahlen sind Prozent vom Pot, mehrere mit Komma. Auch möglich: 3x (Vielfaches), 12bb (Betrag), e (gleich große Schritte bis All-in), a (All-in). Eine Donk-Bet ist ein Einsatz gegen den Spieler, der zuletzt geraist hat.'),
      h('div', { cls: 'felder', style: { 'grid-template-columns': 'repeat(4, minmax(0, 1fr))' } }, field('Rake in Prozent', rake), numberField('Rake höchstens in bb', 'cap', '0 heißt keine Grenze'), numberField('Genauigkeit in % Pot', 'target', 'kleiner dauert länger', 0.01), numberField('Höchstens Durchläufe', 'maxIter', null, 10), numberField('All-in anbieten bis', 'addAllin', 'mal Pot'), numberField('All-in statt fast All-in', 'forceAllin', 'Rest kleiner als Anteil'), numberField('Ähnliche Größen', 'merge', 'zusammenlegen ab Abstand'), numberField('Einsätze je Straße', 'maxBets', 'höchstens, 0 heißt beliebig'))), { width: '54rem', onclose: () => drawFine() });
  };
  const fineBox = h('div'), drawFine = () => clear(fineBox, h('div', { cls: 'feld' }, h('span', 'Genauigkeit'), choice([[1, 'Schnell', 'Abstand zum Optimum höchstens 1 % vom Pot'], [0.5, 'Normal', 'höchstens 0,5 % vom Pot'], [0.2, 'Genau', 'höchstens 0,2 % vom Pot, dauert länger']], cfg.target, v => { cfg.target = v; changed(); }, 'Genauigkeit', 'breit')));

  const editor = (k, i) => { const e = rangeEditor(cfg[k], v => { cfg[k] = v; changed(); }, { title: '', extra: preflopButton(t => e.set(t), { hero: names()[i] === 'OOP' || names()[i] === 'IP' ? undefined : names()[i] }) }); return e; }, R = [editor('oop', 0), editor('ip', 1)];
  const label = () => { const [a, b] = names(); R[0].title(a === 'OOP' ? 'Ohne Position' : `${a}, ohne Position`); R[1].title(b === 'IP' ? 'In Position' : `${b}, in Position`); };
  const usePreset = p => { Object.assign(cfg, p); R[0].set(cfg.oop); R[1].set(cfg.ip); inputs.pot.value = num(cfg.pot, 3, 0); inputs.stack.value = num(cfg.stack, 3, 0); label(); drawSizes(); changed(); };
  const go = button(startLabel, async () => { if (bad && !noBoard) { toast('So passt die Rechnung nicht. Sieh dir den Hinweis über dem Knopf an.', 'fehler'); return; } await onstart(cfg); }, { cls: 'haupt gross', icon: 'play' });
  label(); drawBoard(); drawSizes(); drawFine(); changed();
  const right = h('section', { cls: 'tafel rechts' }, noBoard ? extra : h('div', { cls: 'stapel dicht' }, h('div', { cls: 'titelzeile' }, h('h2', 'Board'), h('span', { cls: 'rechts' }, button('Zufällig', random, { cls: 'klein still', icon: 'shuffle' }))), h('div', { cls: 'leiste' }, boardBox, h('span', { cls: 'dehnbar' }, boardText))),
    h('div', { cls: 'stapel dicht' }, h('div', { cls: 'zweispaltig', style: { gap: '.7rem' } }, numberField('Pot in bb', 'pot', null, 0.01), numberField('Stack dahinter in bb', 'stack', null, 0.01)), spr),
    h('div', { cls: 'stapel dicht' }, h('div', { cls: 'titelzeile' }, h('h2', 'Einsatzgrößen'), h('span', { cls: 'rechts' }, button('Anpassen', details, { cls: 'klein still', icon: 'sliders-horizontal' }))), sizeSel, sizeBox), noBoard ? null : fineBox, noBoard ? null : extra, h('div', { cls: 'fuellt' }), noBoard ? null : est, go);
  return { el: h('div', { cls: 'blatt b-aufbau' }, presetBar(ctx, usePreset), pane('buehne', R[0].el), pane('buehne', R[1].el), right), cfg, go };
}

export function filesDialog(open) {
  const box = h('div', { style: { height: 'min(28rem, 60dvh)', display: 'flex' } }); let d;
  const fill = async () => { const l = (await get('spot/files')).sort((a, b) => b.time - a.time); clear(box, l.length ? pagedRows(l, { zh: 2.6, cols: [h('th', 'Name'), h('th', 'Board'), h('th', { cls: 'r' }, 'Pot'), h('th', { cls: 'r', title: 'Abstand zum Optimum in Prozent vom Pot' }, 'Genauigkeit'), h('th', { cls: 'r' }, 'Größe'), h('th', 'Gespeichert'), h('th', '')], row: f => h('tr', { cls: 'klick', onclick: e => { if (e.target.closest('.knopf')) return; d.close(); open(f.name); } }, h('td', h('button', { type: 'button', cls: 'link', style: { 'text-decoration': 'none', 'font-weight': 600 } }, f.name)), h('td', cards(split(f.board))), h('td', { cls: 'r' }, num(f.pot, 1)), h('td', { cls: 'r' }, f.expl >= 0 ? num(f.expl, 2) + ' %' : ''), h('td', { cls: 'r' }, size(f.size)), h('td', { cls: 'zahl' }, moment(f.time)), h('td', button('', async () => { if (await ask('Lösung löschen?', `„${f.name}“ wird von der Festplatte entfernt.`, 'Löschen', true)) { await post('spot/delete', { name: f.name }); fill(); } }, { cls: 'still klein nur-icon', icon: 'trash-2', label: f.name + ' löschen' }))) }).el : h('p', { cls: 'leise' }, 'Noch keine Lösung gespeichert. Speichern geht nach dem Rechnen.')); };
  d = dialog('Gespeicherte Lösungen', box, { width: '54rem' }); fill().catch(fail);
}
