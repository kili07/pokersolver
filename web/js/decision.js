// Entscheidung anzeigen: Urteil, Möglichkeiten mit EV, Zahlen, Ranges beider Seiten.
// Wird von der Handansicht und vom Üben benutzt.
import { h, clear, num, pct, bb, choice, loading, select, pane, button, klappe } from './lib.js';
import { verdict, verdictKey, actionColors, actionName, actionRows, dot, split, cards, className, COMBO, mixBar, classCount } from './cards.js';
import { matrix, byClass, comboCells, heatLegend, strategyTip, shortAction } from './matrix.js';
import { explain, potOdds } from './words.js';

export const QUALITY = ['grob gerechnet', 'schnell gerechnet', 'genau nachgerechnet'];

export const verdictBox = d => h('div', { cls: 'ergebnis ' + (verdictKey(d.verdict) || '') }, h('div', { cls: 'titelzeile' }, verdict(d.verdict, d.loss, true), h('span', { cls: 'klein leise rechts' }, `${d.spot}, ${d.street ? QUALITY[d.quality] : 'Preflop-Lösung'}`)), h('p', explain(d).join(' ')));

export function optionRows(d, hover) {
  const colors = actionColors(d.options, d.street ? d.pot : 0);
  return actionRows(d.options.map((o, i) => ({ name: actionName(o, { pot: d.street ? d.pot : 0 }), color: colors[i], f: o.f, ev: o.ev, best: i === d.best, played: i === d.played, note: i === d.played ? 'deine Wahl' : i === d.best ? 'beste Wahl' : '', tip: `Der Solver spielt das zu ${pct(o.f)}. Erwarteter Gewinn ab hier: ${num(o.ev, 2)} bb, Fold zählt als 0.` })), { hover });
}
export function facts(d) {
  const out = [['Pot', bb(d.pot)]];
  if (d.call > 0) out.push(['Zu zahlen', bb(Math.min(d.call, d.stack))], ['Nötige Equity', pct(potOdds(d))]);
  if (d.eq !== undefined) out.push(['Deine Equity', pct(d.eq)]);
  if (d.madeName) out.push(['Deine Hand', d.made === 0 && d.draw ? d.drawName : d.madeName + (d.draw ? ' und ' + d.drawName : '')]);
  out.push(['Dein Stack', bb(d.stack)]);
  return h('dl', { cls: 'fakten' }, out.map(([a, b]) => h('div', h('dt', a), h('dd', b))));
}

// Kommt ein Gegner in der Lösung fast nur noch mit ein paar Händen an, hängt der Verlust stark an diesen wenigen Händen.
function narrow(r) {
  if (r.classes) return null;
  const few = r.players.filter(p => !p.hero).map(p => { const s = p.w.reduce((a, b) => a + b, 0), q = p.w.reduce((a, b) => a + b * b, 0), by = {}; p.c.forEach((c, i) => { const k = COMBO.cls[c]; by[k] = (by[k] || 0) + p.w[i]; }); return { name: p.name, n: q ? s * s / q : 99, top: Object.entries(by).sort((a, b) => b[1] - a[1]).slice(0, 3).map(x => className(+x[0])) }; }).filter(x => x.n < 12);
  return few.length ? few.map(x => `${x.name} kommt in der Lösung nur noch mit sehr wenigen Händen hierher, vor allem mit ${x.top.slice(0, -1).join(', ')}${x.top.length > 1 ? ' und ' : ''}${x.top.at(-1)}.`).join(' ') + ' Ein lockerer Gegner hat auch andere Hände. Die Höhe des Verlusts ist hier nur ein grober Wert.' : null;
}

// Fläche mit den Ranges: Spieler und Anzeige wählbar. load() liefert {actions, players, classes}.
// spot(i) hebt die Hände einer Aktion hervor.
export function rangeStage(load, { combo = -1, pot = 0, title = 'Ranges an dieser Stelle' } = {}) {
  const el = pane('buehne', h('div', { cls: 'titelzeile' }, h('h2', title)), loading('Ranges werden gerechnet')), api = { el, spot() {} };
  load().then(r => fill(r), e => { if (!e.quiet) clear(el, h('div', { cls: 'titelzeile' }, h('h2', title)), h('p', { cls: 'leise' }, e.message)); });
  function fill(r) {
    let who = Math.max(0, r.players.findIndex(p => p.hero)), show = 'strategie', W = () => null;
    const colors = actionColors(r.actions, pot), names = r.actions.map(a => actionName(a, { pot })), warn = narrow(r);
    const top = h('div', { cls: 'titelzeile' }), foot = h('div', { cls: 'titelzeile' });
    const m = matrix({ label: 'Range', own: combo >= 0 ? COMBO.cls[combo] : -1, tip: k => strategyTip(k, W(k), r.actions, colors, pot), pick: k => {
      const p = r.players[who], z = W(k); if (!z || !(z.w > 0)) return;
      klappe(m.grid.children[k], h('div', { cls: 'stapel dicht', style: { width: '30rem', 'max-width': '86vw' } }, h('h3', `${className(k)}, ${pct(z.full)} noch dabei`), r.classes ? strategyTip(k, z, r.actions, colors, pot).slice(1) : comboCells(p, z.list, p.s ? r.actions : [], colors, pot)));
    } });
    const draw = () => {
      const p = r.players[who], strat = !!p.s, mode = strat ? show : 'range'; let hi = 0, lo = 0, total = 0;
      if (r.classes) W = k => ({ w: p.w[k] * classCount(k), full: p.w[k], s: p.s?.map(s => s[k]) || [], e: p.e?.map(e => e[k]) || [] }); else { const z = byClass(p); W = k => z[k]; }
      const all = Array.from({ length: 169 }, (_, k) => W(k)).filter(z => z?.full > 0.004), most = Math.max(0.001, ...all.map(z => z.full)), freq = strat ? p.s.map(() => 0) : null;
      all.forEach(z => { total += z.w; freq?.forEach((_, i) => { freq[i] += z.w * z.s[i]; }); if (strat) { const b = Math.max(...z.e); hi = Math.max(hi, b); lo = Math.min(lo, b); } });
      const label = x => x.hero ? 'Du, ' + x.name : x.name;
      clear(top, r.players.length > 3 ? select(r.players.map((x, i) => [i, label(x)]), who, v => { who = +v; draw(); }, { 'aria-label': 'Spieler', style: { width: 'auto' } }) : r.players.length > 1 ? choice(r.players.map((x, i) => [i, label(x), x.hero ? 'Deine eigene Range' : 'Womit der Gegner hier ankommt']), who, v => { who = v; draw(); }, 'Spieler') : h('h2', title),
        h('span', { cls: 'rechts' }, warn ? button('', () => {}, { icon: 'info', cls: 'still klein nur-icon', label: warn }) : null, strat ? choice([['strategie', 'Strategie'], ['ev', 'EV', 'EV der besten Aktion in bb'], ['range', 'Range', 'Wie viel von jeder Hand noch dabei ist']], show, v => { show = v; draw(); }, 'Anzeige') : null, r.classes || !p.m ? null : button('', e => klappe(e.currentTarget, h('div', { style: { width: '27rem', 'max-width': '86vw' } }, categories(p, colors, names))), { icon: 'table-2', cls: 'still klein nur-icon', label: 'Was in der Range steckt' })));
      m.draw(k => {
        const z = W(k); if (!z || !(z.full > 0.004)) return {};
        if (mode === 'strategie') return { parts: z.s.map((x, i) => [colors[i], x]), h: r.classes ? 1 : Math.min(1, z.full / most) };
        if (mode === 'ev') { const b = Math.max(...z.e); return { heat: 0.5 + 0.5 * b / Math.max(hi, -lo, 0.01), sub: num(b, Math.abs(b) < 10 ? 1 : 0) }; }
        return { parts: [['call', 1]], h: Math.min(1, z.full / most), sub: z.full < 0.995 ? num(100 * z.full, 0) : '' };
      }, k => { const z = W(k); return z ? (z.s?.length ? z.s.map((x, i) => `${names[i]} ${pct(x)}`).join(', ') : pct(z.full)) : 'nicht in der Range'; });
      const info = h('span', { cls: 'klein leise zahl rechts' }, `${num(100 * total / 1326, 1)} % der Hände`);
      clear(foot, mode === 'strategie' ? h('div', { cls: 'legende' }, r.actions.map((a, i) => h('span', { cls: 'spitze a-' + colors[i], title: `${names[i]}: so oft spielt die ganze Range diesen Zug`, onpointerenter: () => m.spot(i), onpointerleave: () => m.spot(-1) }, dot(colors[i]), h('span', shortAction(a, pot) + ' ', h('b', pct(freq[i] / (total || 1))))))) : mode === 'ev' ? heatLegend(`${num(-Math.max(hi, -lo), 1)} bb`, `${num(Math.max(hi, -lo), 1)} bb`) : h('span', { cls: 'leise' }, `Range von ${p.hero ? 'dir' : p.name}`), info);
      api.spot = i => { if (mode === 'strategie') m.spot(i); };
    };
    draw(); clear(el, top, m.el, foot);
  }
  return api;
}

export const MADE = ['Nichts', 'Ass hoch', 'Schwaches Paar', 'Mittleres Paar', 'Top Pair, schwacher Kicker', 'Top Pair, guter Kicker', 'Overpair', 'Zwei Paare', 'Trips', 'Set', 'Straße', 'Flush', 'Full House', 'Vierling', 'Straight Flush'];
export const DRAW = ['kein Draw', 'Backdoor-Flushdraw', 'Gutshot', 'Offener Straßendraw', 'Flushdraw', 'Nut-Flushdraw', 'Kombi-Draw'];
// Was steckt in der Range? Anteil je Handkategorie und was sie tut
// pick({key, v, name}) wird beim Klick auf eine Kategorie gerufen
export function categories(p, colors, names, pick) {
  if (!p.m) return null;
  const group = (key, label) => {
    const g = label.map(() => ({ w: 0, s: p.s ? p.s.map(() => 0) : null })); let all = 0;
    p.c.forEach((_, i) => { const x = g[key[i]]; if (!x) return; x.w += p.w[i]; all += p.w[i]; if (p.s) p.s.forEach((s, a) => { x.s[a] += p.w[i] * s[i]; }); });
    return g.map((x, i) => ({ ...x, v: i, name: label[i], share: x.w / all })).filter(x => x.share > 0.004);
  };
  const tab = (title, rows, key) => h('table', { cls: 'dicht' }, h('thead', h('tr', h('th', title), h('th', { cls: 'r' }, 'Anteil'), p.s ? h('th', { cls: 'spielweise' }, 'Spielweise') : null)), h('tbody', rows.map(x => h('tr', { cls: pick ? 'klick' : '', title: pick ? 'Nur diese Hände zeigen' : undefined, onclick: pick && (() => pick({ key, v: x.v, name: x.name })) }, h('td', x.name), h('td', { cls: 'r' }, pct(x.share, 1)), p.s ? h('td', mixBar(x.s.map(s => s / x.w), colors, false, names)) : null))));
  const made = group(p.m, MADE).reverse(), draws = p.d ? group(p.d, DRAW).reverse().filter(x => x.name !== DRAW[0]) : [];
  return h('div', { cls: 'stapel' }, tab('Gemachte Hände', made, 'm'), draws.length ? tab('Draws', draws, 'd') : null);
}

// Statt des Tischs auf niedrigen Bildschirmen: eigene Karten, Board und Pot in einer Zeile
export const tableLine = (mine, board, text) => h('div', { cls: 'tischzeile' }, cards(mine, 'gross'), board.length ? cards(board, 'gross') : null, h('span', { cls: 'zahl' }, text));
