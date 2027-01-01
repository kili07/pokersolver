// ICM: Turnierchips in Preisgeld umrechnen.
import { h, clear, post, button, head, pane, num, pct, signed, debounce, field, store, readNum, select } from './lib.js';
import { POS } from './positions.js';
import { go } from './app.js';

const PRE = { sng: ['Sit and Go, 3 Preise', [5000, 3200, 1800, 1000], [50, 30, 20]], sechs: ['6er Sit and Go, 2 Preise', [2600, 2100, 1700, 1300, 800, 500], [65, 35]], final: ['Finaltisch, 9 Spieler', [42, 36, 31, 27, 22, 18, 14, 9, 6], [300, 210, 150, 110, 80, 60, 45, 35, 28]], sat: ['Satellite, 3 Tickets', [9000, 7000, 5000, 3000], [100, 100, 100]] };
export default async function (root, ctx, bar) {
  const S = { stacks: [5000, 3200, 1800, 1000], prizes: [50, 30, 20], blind: '', ...store.get('icm2', {}) }, left = pane(''), out = pane(''), mid = pane('');
  const clean = l => l.filter(x => x > 0), keep = () => { store.set('icm2', S); calc(); };
  const column = (k, title, label) => h('div', { cls: 'stapel dicht' }, h('h3', title), Array.from({ length: 9 }, (_, i) => { const e = h('input', { type: 'text', inputmode: 'decimal', 'aria-label': `${label} ${i + 1}`, value: S[k][i] > 0 ? num(S[k][i], 2, 0).replace(/\./g, '') : '', placeholder: '' }); e.addEventListener('input', () => { const v = e.value.trim() ? readNum(e.value) : 0; e.setAttribute('aria-invalid', String(!(v >= 0))); S[k][i] = v >= 0 ? v : 0; keep(); }); return h('label', { cls: 'nummernfeld' }, h('span', i + 1), e); }));
  const draw = () => clear(left, h('div', { cls: 'titelzeile' }, h('h2', 'Turnier'), h('span', { cls: 'rechts' }, select([['', 'Vorlage'], ...Object.entries(PRE).map(([k, v]) => [k, v[0]])], '', k => { if (!k) return; S.stacks = [...PRE[k][1]]; S.prizes = [...PRE[k][2]]; draw(); keep(); }, { 'aria-label': 'Vorlage' }))), h('div', { cls: 'zweispaltig' }, column('stacks', 'Stacks', 'Stack'), column('prizes', 'Preise ab Platz 1', 'Preis')), h('p', { cls: 'klein leise' }, 'ICM rechnet Chips in Preisgeld um. So siehst du, wie teuer ein All-in kurz vor den Preisen wirklich ist.'), h('div', { cls: 'fuellt' }), push);
  const blind = h('input', { type: 'text', inputmode: 'decimal', value: S.blind, placeholder: 'z. B. 200', oninput: () => { S.blind = blind.value; store.set('icm2', S); } });
  const push = h('div', { cls: 'stapel dicht trenn' }, h('h3', 'All-in oder Fold rechnen'), h('div', { cls: 'leiste', style: { 'align-items': 'end' } }, h('span', { cls: 'dehnbar' }, field('Big Blind', blind)), button('Mit Preisgeld rechnen', () => {
    const b = readNum(blind.value), s = clean(S.stacks); if (!(b > 0) || s.length < 2) { blind.setAttribute('aria-invalid', 'true'); blind.focus(); return; }
    store.set('preflop', { ...store.get('preflop', {}), players: s.length, own: { players: s.length, depth: 10, sb: 0.5, ante: 0, bbAnte: 1, rake: 0, cap: 0, pushFold: true, limp: false, stacks: s.map(x => Math.max(1, Math.round(10 * x / b) / 10)), payouts: clean(S.prizes) } }); go('preflop');
  }, { icon: 'play', title: 'Öffnet die Preflop-Tabellen mit diesen Stacks und Preisen. Die Stacks gelten in der Reihenfolge am Tisch, der letzte ist der Big Blind.' })));
  const calc = debounce(async () => {
    const stacks = clean(S.stacks), payouts = clean(S.prizes);
    if (stacks.length < 2 || !payouts.length) { clear(mid, h('p', { cls: 'leise' }, 'Trage links mindestens zwei Stacks und ein Preisgeld ein.')); clear(out); return; }
    try {
      const r = await post('icm', { stacks, payouts }); if (!ctx.alive()) return; const sum = stacks.reduce((a, b) => a + b, 0), seats = POS[stacks.length] || [];
      clear(mid, h('h2', 'Was die Stacks wert sind'), h('table', h('thead', h('tr', h('th', 'Spieler'), h('th', { cls: 'r' }, 'Stack'), h('th', { cls: 'r' }, 'Chips'), h('th', { cls: 'r', title: 'Erwartetes Preisgeld nach ICM' }, 'Wert'), h('th', { cls: 'r' }, 'Preisgeld'), h('th', { cls: 'r', title: 'Unterschied zum reinen Anteil an den Chips' }, 'Gegenüber Chips'))), h('tbody', stacks.map((s, i) => h('tr', h('td', h('b', i + 1), seats[i] ? h('span', { cls: 'leise' }, ' ' + seats[i]) : null), h('td', { cls: 'r' }, num(s, 1, 0)), h('td', { cls: 'r' }, pct(s / sum, 1)), h('td', { cls: 'r' }, h('b', num(r.value[i], 2))), h('td', { cls: 'r' }, pct(r.value[i] / r.prize, 1)), h('td', { cls: 'r ' + (r.value[i] >= r.chip[i] ? 'plus' : 'minus') }, signed(r.value[i] - r.chip[i], 2)))))),
        h('p', { cls: 'klein leise' }, `Insgesamt ${num(r.prize, 2, 0)} Preisgeld. Große Stacks sind weniger wert als ihr Anteil an den Chips, kleine mehr.`));
      clear(out, h('h2', 'Equity, die du für ein All-in brauchst'), h('p', { cls: 'klein leise' }, 'Zeile: du. Spalte: dein Gegner. Ohne Preisstufen wären es immer 50 %. Chips, die schon im Pot liegen, senken die Zahl.'), r.need ? h('div', { cls: 'hitzeraster', style: { 'grid-template-columns': `2rem repeat(${stacks.length}, minmax(0, 1fr))` } }, h('span'), stacks.map((_, j) => h('b', j + 1)), r.need.flatMap((z, i) => [h('b', i + 1), ...z.map((x, j) => i === j ? h('span') : h('span', { cls: 'feldwert', title: `Spieler ${i + 1} gegen Spieler ${j + 1}: ${pct(x, 1)}`, style: { background: `color-mix(in oklab, var(--mitte), var(--schlecht) ${Math.round(Math.max(0, Math.min(1, (x - 0.5) * 2.6)) * 85)}%)` } }, pct(x, stacks.length > 6 ? 0 : 1)))])) : null);
    } catch (e) { clear(mid, h('p', { cls: 'minus' }, e.message)); clear(out); }
  }, 150);
  draw(); clear(root, head('Preflop', { tabs: bar }), h('div', { cls: 'blatt b-icm' }, left, mid, out)); calc();
}
