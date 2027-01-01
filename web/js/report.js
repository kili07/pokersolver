// Flop-Report: ein Spot über viele Flops, mit Gruppen, Filtern und Tabelle.
import { h, clear, get, post, button, head, pane, num, int, pct, span, select, choice, field, store, sleep, fail, pagedTable, loading } from './lib.js';
import { cards, split, actionColors, actionName, actionRows, mixBar, RANKS } from './cards.js';
import { setupForm, sides, DEFAULT } from './spotsetup.js';
import { go } from './app.js';

const WORD = { suits: { 3: 'Drei Farben', 2: 'Zwei Farben', 1: 'Eine Farbe' }, pair: { nein: 'Ohne Paar', ja: 'Mit Paar' }, join: { weit: 'Weit auseinander', nah: 'Nah beieinander', eng: 'Straße möglich' } };
// "b3.5" aus dem Rechenkern wird eine Aktion
const action = s => s[0] === 'x' ? { kind: 'check', to: 0 } : s[0] === 'f' ? { kind: 'fold', to: 0 } : s[0] === 'c' ? { kind: 'call', to: 0 } : { kind: s[0] === 'r' ? 'raise' : 'bet', to: parseFloat(s.slice(1)) || 0, allin: /a$/i.test(s) };
function traits(f) {
  const c = split(f), r = c.map(x => 12 - RANKS.indexOf(x[0])).sort((a, b) => b - a), u = [...new Set(r)], low = u.map(x => x === 12 ? -1 : x), width = l => Math.max(...l) - Math.min(...l), w = u.length === 3 ? Math.min(width(u), width(low)) : 99;
  return { high: RANKS[12 - r[0]], suits: new Set(c.map(x => x[1])).size, pair: u.length < 3 ? 'ja' : 'nein', join: w <= 4 ? 'eng' : u.length === 3 && w <= 7 ? 'nah' : 'weit' };
}
const TITLE = { high: 'Höchste Karte', suits: 'Farben', pair: 'Paar', join: 'Zusammenhang' }, label = (k, v) => k === 'high' ? ({ A: 'Ass', K: 'König', Q: 'Dame', J: 'Bube', T: 'Zehn' }[v] || v) + ' hoch' : WORD[k][v];

export default async function (root, ctx, bar) {
  const st = await get('report/status'); if (!ctx.alive()) return;
  if (ctx.seg[1] === 'neu' || !st.total) return setup(root, ctx, bar, st.total > 0);
  return view(root, ctx, bar);
}

function setup(root, ctx, bar, open) {
  const o = { count: 95, exact: false, ...store.get('report', {}) }, keep = () => store.set('report', o), hint = h('p', { cls: 'klein leise' });
  const say = () => { hint.textContent = o.exact ? 'Jeder Flop wird vollständig gelöst. Das dauert je Flop so lange wie im Solver.' : 'Der Flop wird mit allen Händen gerechnet, Turn und River über Stichproben. Etwa eine Sekunde je Flop und Kern.'; };
  const extra = h('div', { cls: 'stapel dicht' }, h('h2', 'Welche Flops?'), h('p', { cls: 'klein' }, 'Der Report rechnet denselben Spot auf vielen Flops. So siehst du, wo eine Range oft setzt, groß setzt oder checkt.'), select([[25, '25 Flops, grober Überblick'], [49, '49 Flops'], [95, '95 Flops, guter Querschnitt'], [184, '184 Flops'], [1755, 'Alle 1755 Flops']], o.count, v => { o.count = +v; keep(); }, { 'aria-label': 'Anzahl der Flops' }), choice([[false, 'Schnell'], [true, 'Genau']], o.exact, v => { o.exact = v; keep(); say(); }, 'Rechnung', 'breit'), hint);
  say();
  const f = setupForm(store.get('spot', DEFAULT), { ctx, startLabel: 'Report starten', noBoard: true, extra, onstart: async cfg => { await post('report/start', { config: cfg, count: o.count, exact: o.exact }); store.set('reportcfg', cfg); go('solver/report?' + Date.now()); } });
  clear(root, head('Solver', { tabs: bar, right: open ? button('Zum offenen Report', () => go('solver/report'), { icon: 'arrow-left' }) : null }), f.el);
}

async function view(root, ctx, bar) {
  let S = null, rows = [], side = 1, sort = ['weight', -1], group = 'high', filter = { high: '', suits: '', pair: '', join: '' }, sorted = [];
  const cfg = store.get('reportcfg', null), who = cfg ? sides(cfg) : ['OOP', 'IP'], stat = h('span', { cls: 'rechts leiste' }), left = pane('', loading('Gleich erscheinen die ersten Flops')), right = pane('eng'), filters = h('div', { cls: 'leistenplatz' });
  const acts = () => S.names[side].map(action), cols = () => actionColors(acts(), S.pot), nameOf = (a, long) => a.kind === 'bet' ? `${a.allin ? 'All-in' : 'Bet'} ${num(100 * a.to / S.pot, 0)} %` : actionName(a, { unit: long ? ' bb' : '' }), names = () => acts().map(a => nameOf(a));
  const pass = r => Object.entries(filter).every(([k, v]) => v === '' || String(r.t[k]) === v);
  const mean = l => { const w = l.reduce((s, r) => s + r.w, 0) || 1, A = S.names[side].length, f = Array(A).fill(0), ev = [0, 0], eq = [0, 0]; for (const r of l) { r.f[side].forEach((x, i) => { f[i] += r.w * x / w; }); for (let k = 0; k < 2; k++) { ev[k] += r.w * r.ev[k] / w; eq[k] += r.w * r.eq[k] / w; } } return { f, ev, eq, n: l.length, w }; };
  const eqr = m => m.ev[side] / (S.pot * Math.max(0.01, m.eq[side]));
  const drawStat = () => clear(stat, h('span', { cls: 'zahl' }, S.running ? [h('span', { cls: 'dreht' }), ' '] : null, h('b', S.running ? 'Rechnet' : S.error ? 'Abgebrochen' : S.done < S.total ? 'Angehalten' : 'Fertig'), S.error ? `: ${S.error}` : `, ${int(S.done)} von ${int(S.total)} Flops in ${span(S.seconds)}`, S.running && S.done > 3 ? `, noch ${span(S.seconds / S.done * (S.total - S.done))}` : ''), S.running ? h('progress', { max: S.total, value: S.done, 'aria-label': 'Fortschritt', style: { width: '8rem' } }) : null,
    S.running ? button('Anhalten', () => post('report/stop'), { cls: 'klein', icon: 'square' }) : null, rows.length ? button('Als CSV speichern', csv, { cls: 'klein', icon: 'save' }) : null);
  function csv() {
    const n = [0, 1].map(k => S.names[k].map(s => nameOf(action(s)))), dec = x => String(Math.round(x * 1e4) / 1e4).replace('.', ',');
    const text = [['Flop', 'Gewicht', 'EV OOP', 'EV IP', 'Equity OOP', 'Equity IP', ...n[0].map(x => 'OOP ' + x), ...n[1].map(x => 'IP ' + x)].join(';'), ...rows.map(r => [r.flop, dec(r.w), ...r.ev.map(dec), ...r.eq.map(dec), ...r.f[0].map(dec), ...r.f[1].map(dec)].join(';'))].join('\r\n');
    const a = h('a', { href: URL.createObjectURL(new Blob(['\ufeff' + text], { type: 'text/csv' })), download: 'flop-report.csv' }); document.body.append(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 5000);
  }
  const val = { flop: r => -[...split(r.flop)].reduce((s, x) => s * 13 + RANKS.indexOf(x[0]), 0), weight: r => r.w, ev: r => r.ev[side], eq: r => r.eq[side], eqr }, by = k => k[0] === 'f' && k !== 'flop' ? r => r.f[side][+k.slice(1)] : val[k];
  const drawFilters = () => clear(filters, choice([[0, `${who[0]} als Erster`, 'Ohne Position'], [1, `${who[1]} nach Check`, 'In Position']].map(x => [...x, S && !S.names[x[0]].length]), side, v => { side = v; sort = ['weight', -1]; built = ''; draw(); }, 'Wer handelt'),
    select([['', 'Alle Höhen'], ...[...RANKS].map(r => [r, label('high', r)])], filter.high, v => { filter.high = v; draw(); }, { 'aria-label': TITLE.high, cls: filter.high ? 'gesetzt' : '' }), ...['suits', 'pair', 'join'].map(k => select([['', { suits: 'Alle Farben', pair: 'Mit und ohne Paar', join: 'Jeder Zusammenhang' }[k]], ...Object.entries(WORD[k])], filter[k], v => { filter[k] = v; draw(); }, { 'aria-label': TITLE[k], cls: filter[k] ? 'gesetzt' : '' })),
    Object.values(filter).some(Boolean) ? button('Zurücksetzen', () => { filter = { high: '', suits: '', pair: '', join: '' }; draw(); }, { cls: 'still klein', icon: 'x' }) : null, stat);
  let table = null, built = '';
  const build = () => { // Tabelle der Flops, neu nur bei anderen Spalten
    const c = cols(), nm = names(), th = (t, k, tip) => h('th', { cls: k === 'flop' ? '' : 'r', title: tip, 'data-k': k }, h('button', { type: 'button', onclick: () => { sort = [k, sort[0] === k ? -sort[1] : -1]; draw(); } }, t));
    table = pagedTable({ zh: 2.5, none: 'Kein Flop passt zu diesem Filter.', cols: [th('Flop', 'flop'), h('th', { style: { width: '24%' } }, 'Aktionen'), ...nm.map((t, i) => th(t, 'f' + i)), th('EV', 'ev', `EV von ${who[side]} in bb`), th('Equity', 'eq'), th('EQR', 'eqr', 'Wie viel der Equity wirklich gewonnen wird')], load: (a, n) => ({ rows: sorted.slice(a, a + n), total: sorted.length }),
      row: r => h('tr', { cls: cfg ? 'klick' : '', title: cfg ? 'Diesen Flop im Solver öffnen' : undefined, onclick: cfg && (() => { store.set('spot', { ...cfg, board: r.flop }); go('solver/neu'); }) }, h('td', cards(split(r.flop))), h('td', mixBar(r.f[side], c, false)), r.f[side].map(x => h('td', { cls: 'r' }, pct(x))), h('td', { cls: 'r' }, num(r.ev[side], 2)), h('td', { cls: 'r' }, pct(r.eq[side], 1)), h('td', { cls: 'r' }, pct(eqr(r)))) });
    clear(right, table.el); built = side + '|' + nm.join();
  };
  function draw() {
    if (!rows.length) { drawStat(); return; }
    if (!S.names[side].length) side = 1 - side; drawFilters(); drawStat();
    const list = rows.filter(pass), all = mean(list), c = cols(), nm = names(), order = { high: [...RANKS], suits: ['3', '2', '1'], pair: ['nein', 'ja'], join: ['weit', 'nah', 'eng'] }[group], groups = order.map(v => [v, list.filter(r => String(r.t[group]) === v)]).filter(x => x[1].length), f = by(sort[0]);
    sorted = [...list].sort((a, b) => sort[1] * (f(a) - f(b))); if (built !== side + '|' + nm.join()) build(); else table.go(0);
    table.thead.querySelectorAll('th[data-k]').forEach(t => { if (t.dataset.k === sort[0]) t.setAttribute('aria-sort', sort[1] > 0 ? 'ascending' : 'descending'); else t.removeAttribute('aria-sort'); });
    clear(left, h('div', { cls: 'titelzeile' }, h('h2', `Im Schnitt über ${int(list.length)} Flops`), h('span', { cls: 'rechts zahl leise' }, `EV ${num(all.ev[side], 2)} bb, Equity ${pct(all.eq[side], 1)}`)), list.length ? actionRows(nm.map((t, i) => ({ name: t, color: c[i], f: all.f[i] })), { ev: false }) : null,
      h('div', { cls: 'titelzeile' }, h('h2', 'Nach Art des Flops')), choice(Object.entries(TITLE), group, v => { group = v; draw(); }, 'Gruppieren', 'breit'),
      h('div', { cls: 'fuellt rollt' }, h('table', { cls: 'dicht' }, h('thead', h('tr', h('th', TITLE[group]), h('th', { cls: 'r' }, 'Flops'), h('th', { style: { width: '38%' } }, 'Aktionen'), h('th', { cls: 'r' }, 'EV'), h('th', { cls: 'r' }, 'Equity'))), h('tbody', groups.map(([v, l]) => { const m = mean(l), on = filter[group] === v; return h('tr', { cls: 'klick', 'aria-selected': on ? 'true' : undefined, title: on ? 'Filter aufheben' : 'Nur diese Flops zeigen', onclick: () => { filter[group] = on ? '' : v; draw(); } }, h('td', label(group, v)), h('td', { cls: 'r' }, int(l.length)), h('td', mixBar(m.f, c, false, nm)), h('td', { cls: 'r' }, num(m.ev[side], 2)), h('td', { cls: 'r' }, pct(m.eq[side], 1))); })))));
  }
  clear(root, head('Solver', { tabs: bar, sub: cfg ? `${cfg.name ? cfg.name + ', ' : ''}Pot ${num(cfg.pot, 1, 0)} bb, Stack ${num(cfg.stack, 1, 0)} bb` : null, right: button('Neuer Report', () => go('solver/report/neu'), { icon: 'plus' }) }), h('div', { cls: 'blatt b-report' }, filters, left, right)); drawFilters();
  (async () => {
    let last = 0;
    while (ctx.alive()) {
      try { S = await get('report/status', { from: rows.length }); } catch (e) { fail(e); return; }
      if (!ctx.alive()) return; if (S.done < rows.length) rows = [];
      for (const [flop, w, e0, e1, q0, q1, f0, f1] of S.rows) rows.push({ flop, w, ev: [e0, e1], eq: [q0, q1], f: [f0, f1], t: traits(flop) });
      if (!S.running || Date.now() - last > 1500) { last = Date.now(); draw(); } else drawStat();
      if (!S.running) break; await sleep(700);
    }
  })();
}
