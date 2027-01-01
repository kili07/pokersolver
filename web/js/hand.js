// Eine Hand nachspielen: links der Ablauf, in der Mitte Tisch und Urteil, rechts die Ranges.
import { h, clear, get, post, button, head, pane, num, signed, moment, loading, icon, copyText, query, dialog, store, bb, plural, check, debounce, wide, fitStage, fail } from './lib.js';
import { cards, hole, table, verdict, cardNo, actionName } from './cards.js';
import { verdictBox, optionRows, facts, rangeStage, tableLine } from './decision.js';
import { STREET } from './words.js';
import { isBlind, stateAt, actText, seatOrder, dealerAt } from './replay.js';
import { filterOf, handUrl } from './hands.js';
import { go } from './app.js';

export default async function (root, ctx) {
  const id = +ctx.seg[0]; clear(root, head('Hand'), pane('', loading('Hand wird geladen')));
  const data = await get('hand', { id }); if (!ctx.alive()) return;
  const H = data.hand, R = data.review || {}, D = R.decisions || [], me = H.hero, my = H.players[me], bySeat = seatOrder(H);
  const byAct = new Map(D.map(d => [d.i, d])), filter = filterOf(ctx.query), link = query(filter);
  const combo = my?.cards?.length === 2 ? (() => { const [a, b] = my.cards.map(cardNo).sort((x, y) => x - y); return b * (b - 1) / 2 + a; })() : -1;
  const wrong = D.filter(d => d.verdict === 2), worst = [...wrong].sort((a, b) => b.loss - a.loss)[0], last = H.acts.length; // letzter Schritt: Ergebnis
  let at = +(ctx.query.get('i') ?? (worst ? worst.i : D.length ? D[D.length - 1].i : last));

  // ---- Kopf ----
  let star = data.star;
  const starBtn = button('', async () => { star = !star; await post('hand/star', { id, on: star }); drawStar(); }, { cls: 'still nur-icon', icon: 'star', label: 'Hand merken' });
  const drawStar = () => { starBtn.setAttribute('aria-pressed', star); const t = star ? 'Nicht mehr merken' : 'Hand merken'; starBtn.dataset.tip = t; starBtn.setAttribute('aria-label', t); starBtn.querySelector('svg').style.fill = star ? 'currentColor' : 'none'; };
  drawStar();
  const prev = button('', () => {}, { icon: 'chevron-left', label: 'Vorige Hand in der Liste', cls: 'nur-icon', disabled: true }), next = button('', () => {}, { icon: 'chevron-right', label: 'Nächste Hand in der Liste', cls: 'nur-icon', disabled: true });
  neighbours().catch(() => {});
  async function neighbours() {
    let off = 0; const L = 400;
    for (;;) {
      const r = await get('hands', { ...filter, limit: L, offset: off }); if (!ctx.alive()) return;
      const k = r.rows.findIndex(x => x.id === id);
      if (k < 0) { off += L; if (off >= Math.min(r.total, 20000)) return; continue; }
      const set = async (b, n) => { if (n < 0 || n >= r.total) return; const row = r.rows[n - off] || (await get('hands', { ...filter, limit: 1, offset: n })).rows[0]; if (row) { b.disabled = false; b.addEventListener('click', () => { location.hash = handUrl(row, link); }); } };
      set(prev, off + k - 1); set(next, off + k + 1); return;
    }
  }
  const raw = async () => { const t = await get('hand/raw', { id }); dialog('Originaltext', h('div', { cls: 'stapel' }, h('pre', { cls: 'roh' }, t), h('div', button('Kopieren', () => copyText(t), { icon: 'copy' }))), { width: '54rem' }); };
  const net = R.net ?? my?.net ?? 0, title = h('div', { cls: 'titelzeile', style: { gap: '1rem' } }, my?.cards ? cards(hole(my.cards), 'gross') : null, h('h1', my?.pos || 'Hand'), h('b', { cls: 'zahl ' + (net < 0 ? 'minus' : net > 0 ? 'plus' : ''), style: { 'font-size': '1.2rem' } }, signed(net, 1) + ' bb'));
  const header = head(title, { sub: `${H.sb}/${H.bb}${H.tourn ? '' : ' ' + H.cur}, ${moment(H.time)}`, right: [starBtn, button('Original', raw, { icon: 'file-text', cls: 'still' }), prev, next, button('Zur Liste', () => { location.hash = '#/haende' + link; }, { icon: 'list-ordered' })] });

  // ---- Ablauf links. Folds der anderen hintereinander werden eine Zeile. ----
  const rows = new Map(), list = h('div', { cls: 'ablauf' }); let st = -1, lines = 0, folds = [];
  const open = s => { st = s; lines++; const k = H.acts.findIndex(a => a.s >= s), x = stateAt(H, s ? (k < 0 ? last : k) : 0, s), names = s ? H.board.slice(s === 1 ? 0 : s + 1, s + 2) : []; list.append(h('h3', STREET[s], names.length ? cards(names) : null, s ? h('span', { cls: 'klein zahl rechts' }, 'Pot ' + bb(x.pot)) : null)); };
  const add = (k, who, text, mark, mine) => { lines++; const el = h('button', { type: 'button', cls: 'zug' + (mine ? ' ich' : ''), onclick: () => show(k) }, h('span', h('span', { cls: 'wer' }, who), h('span', { cls: 'zahl' }, text)), h('span', mark)); rows.set(k, el); list.append(el); };
  const flush = () => { if (folds.length) add(folds.at(-1)[0], folds.length > 1 ? `${folds.length} Sp.` : folds[0][1], folds.length > 1 ? `Fold (${folds.map(f => f[1]).join(', ')})` : 'Fold'); folds = []; };
  H.acts.forEach((a, k) => {
    if (isBlind(a)) return; if (st < a.s) { flush(); while (st < a.s) open(st + 1); }
    const d = byAct.get(k), mine = a.p === me, who = H.players[a.p].pos;
    if (a.a === 'fold' && !mine) { folds.push([k, who]); return; } flush(); add(k, who, actText(a), d ? verdict(d.verdict, d.loss, 'kurz') : null, mine);
  });
  flush(); const reach = H.board.length >= 5 ? 3 : H.board.length - 2; while (st < reach) open(st + 1);
  add(last, 'Ende', 'Pot ' + bb(H.pot), H.rake > 0 ? h('span', { cls: 'klein leise zahl' }, `Rake ${num(H.rake + (H.jackpot || 0), 1)}`) : null);
  const steps = [...rows.keys()].sort((a, b) => a - b), move = n => { const i = steps.indexOf(at); show(steps[Math.max(0, Math.min(steps.length - 1, i + n))]); };
  const nextErr = () => { const l = wrong.map(d => d.i).sort((a, b) => a - b); if (l.length) show(l.find(i => i > at) ?? l[0]); };
  const note = h('input', { type: 'text', placeholder: 'Notiz zu dieser Hand', 'aria-label': 'Notiz zu dieser Hand', maxlength: 2000 }), saveNote = debounce(() => post(note.value.trim() ? 'items/save' : 'items/delete', { kind: 'notiz', name: String(id), data: note.value.trim() }).catch(fail), 500);
  note.addEventListener('input', saveNote); get('items', { kind: 'notiz' }).then(l => { const x = l.find(y => y.name === String(id)); if (x) note.value = x.data; }, () => {});
  const shell = h('div', { cls: 'fuellt rollt' }, list); new ResizeObserver(() => { if (wide()) list.style.setProperty('--zh', Math.max(1.42, Math.min(2.15, (shell.clientHeight - 4) / parseFloat(getComputedStyle(document.documentElement).fontSize) / lines - 0.12)) + 'rem'); }).observe(shell);
  const left = pane('eng', shell, h('div', { cls: 'leiste' }, button('', () => show(steps[0]), { icon: 'skip-back', cls: 'klein nur-icon', label: 'Anfang' }), button('', () => move(-1), { icon: 'chevron-left', cls: 'klein nur-icon', label: 'Schritt zurück (Pfeil links)' }), button('', () => move(1), { icon: 'chevron-right', cls: 'klein nur-icon', label: 'Schritt vor (Pfeil rechts)' }), button('', () => show(last), { icon: 'skip-forward', cls: 'klein nur-icon', label: 'Ende' }), wrong.length ? button(wrong.length > 1 ? 'Nächster Fehler' : 'Zum Fehler', nextErr, { cls: 'klein', title: 'Taste N' }) : null), note);

  // ---- Mitte und rechts ----
  const middle = pane(''), fitMiddle = fitStage(middle), blatt = h('div', { cls: 'blatt b-hand' }, left, middle); let right = null, rightFor = null;
  const stageAt = () => {
    const end = at === last, mineNow = !end && H.acts[at].p === me, s = stateAt(H, end ? last : mineNow ? at : at + 1, end ? reach : H.acts[at].s), openAll = store.get('gegner', false);
    const t = table({ board: s.board, pot: s.pot, button: dealerAt(H, bySeat), players: bySeat.map(i => { const x = s.p[i], q = H.players[i], seen = i === me || end || openAll; return { pos: x.pos, stack: end ? q.stack + q.net : x.stack, bet: end ? 0 : x.bet, folded: x.folded, hero: i === me, turn: !end && i === H.acts[at].p, cards: x.folded && i !== me ? null : q.cards?.length ? (seen ? hole(q.cards) : ['?', '?']) : x.folded || i === me ? null : ['?', '?'], note: end && Math.abs(q.net) > 0.005 ? h('b', { cls: 'zahl ' + (q.net > 0 ? 'plus' : 'minus') }, signed(q.net, 1) + ' bb') : null }; }) });
    return [t, tableLine(my?.cards ? hole(my.cards) : [], s.board, 'Pot ' + bb(s.pot))];
  };
  const toSolver = async d => { const r = await get('hand/spot', { id, i: d.i }); store.set('spot', { ...r.config, from: id }); go('solver/neu'); };
  const list2 = () => h('div', D.map(d => h('button', { type: 'button', cls: 'posten', onclick: () => show(d.i) }, h('span', h('b', STREET[d.street] + ' '), actionName(d.options[d.played], { pot: d.street ? d.pot : 0 })), verdict(d.verdict, d.loss), d.verdict === 1 || d.verdict === 2 ? h('span', { cls: 'rat' }, 'Besser: ' + actionName(d.options[d.best], { pot: d.street ? d.pot : 0 })) : null)));
  function show(k) {
    if (!rows.has(k)) k = steps.find(x => x >= k) ?? last;
    at = k; rows.forEach((el, i) => i === k ? el.setAttribute('aria-current', 'true') : el.removeAttribute('aria-current')); if (wide()) rows.get(k).scrollIntoView({ block: 'nearest' });
    const d = byAct.get(k), good = d && d.verdict !== 3 && d.options?.length; history.replaceState(null, '', `#/hand/${id}${query({ ...filter, i: k })}`);
    if (good) {
      if (rightFor !== k) { rightFor = k; const r = rangeStage(() => get('hand/ranges', { id, i: d.i }), { combo, pot: d.street ? d.pot : 0 }); right?.el.remove(); right = r; blatt.append(r.el); }
      clear(middle, stageAt(), verdictBox(d), optionRows(d, i => right.spot(i)), facts(d), h('div', { cls: 'knopfreihe' }, d.street && d.players === 2 ? button('Im Solver genau rechnen', () => toSolver(d), { icon: 'cpu', cls: 'klein' }) : null, button('Alle Hände mit dieser Lage', () => { location.hash = '#/haende' + query({ spot: d.spot, sort: 'verlust' }); }, { cls: 'klein', icon: 'list-ordered' }), button('Diese Lage üben', () => go('ueben' + query({ group: d.group })), { cls: 'klein', icon: 'pencil-line' }))); fitMiddle();
      return;
    }
    rightFor = null; right?.el.remove(); right = { el: pane('', h('h2', 'Deine Entscheidungen'), D.length ? list2() : h('p', { cls: 'leise' }, R.note || (R.decisions ? 'Hier gab es nichts zu entscheiden.' : 'Diese Hand wird noch bewertet.'))), spot() {} }; blatt.append(right.el);
    const text = k === last ? (!R.decisions ? 'Diese Hand wird noch bewertet.' : (wrong.length ? `${plural(wrong.length, 'Fehler kostet', 'Fehler kosten')} zusammen ${num(R.loss, 1)} bb.` : D.length ? 'Keine klaren Fehler.' : '') + (R.ev !== undefined && Math.abs(R.ev - R.net) > 0.05 ? ` All-in bereinigt wäre das Ergebnis ${signed(R.ev, 1)} bb.` : '')) : H.acts[k].p === me ? (R.note || 'Diese Entscheidung wurde nicht bewertet.') : '';
    clear(middle, stageAt(), text ? h('p', { cls: 'text' }, text) : null, check('Gezeigte Karten der Gegner immer offen', store.get('gegner', false), v => { store.set('gegner', v); show(at); })); fitMiddle();
  }
  clear(root, header, blatt); show(at);
  const key = e => { if (e.target.closest('input, textarea, select, dialog, .matrix, .diagramm') || e.ctrlKey || e.metaKey || e.altKey) return; if (e.key === 'ArrowLeft') move(-1); else if (e.key === 'ArrowRight') move(1); else if (e.key === 'n') nextErr(); else return; e.preventDefault(); };
  addEventListener('keydown', key); return () => removeEventListener('keydown', key);
}
