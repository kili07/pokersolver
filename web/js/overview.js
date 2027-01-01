// Übersicht: wo du stehst, was dich am meisten kostet, was als Nächstes dran ist.
import { h, clear, get, post, button, icon, head, pane, num, int, signed, moment, plural, fail, askText, dialog, loading, figure, fitKids } from './lib.js';
import { lineChart, legend } from './charts.js';
import { importFiles, onProgress, poll, report, go } from './app.js';
import { tendency, tendencyLabel, reliability, advice } from './words.js';

// Ablage für Handverläufe. big: für die leere Seite
export function dropzone(done, big) {
  const inp = h('input', { type: 'file', multiple: true, accept: '.txt,.zip,text/plain,application/zip', hidden: true, onchange: async () => { const f = [...inp.files]; inp.value = ''; if (f.length) await run(f); } });
  const say = h('p', { cls: 'klein leise', 'aria-live': 'polite' }, 'Textdateien oder Zip-Dateien. Bekannte Hände werden nicht doppelt gezählt.'), hint = say.textContent;
  const busy = async (text, f) => { clear(say, h('span', { cls: 'dreht' }), ' ', text); try { await f(t => { clear(say, h('span', { cls: 'dreht' }), ' ', t); }); done?.(); } catch (e) { fail(e); } finally { say.textContent = hint; } };
  const run = f => busy('Hände werden gelesen', t => importFiles(f, t));
  const paste = () => { const t = h('textarea', { rows: 12, 'aria-label': 'Handverlauf', placeholder: 'Handverlauf hier einfügen' }); const d = dialog('Text einfügen', h('div', { cls: 'stapel' }, t, h('div', { cls: 'knopfreihe' }, button('Importieren', async () => { if (!t.value.trim()) return; d.close(); await run([new File([t.value], 'Eingefügter Text')]); }, { cls: 'haupt' }))), { width: '48rem' }); t.focus(); };
  const folder = async () => { const s = await get('settings'), p = await askText('Ordner einlesen', 'Pfad des Ordners mit Handverläufen (Unterordner werden mitgelesen)', s.folder, 'Einlesen'); if (p) await busy('Ordner wird gelesen', async () => { report({ ...await post('import/folder', { path: p }), reasons: {} }); poll(); }); };
  const el = h('div', { cls: 'ablage' + (big ? ' weit' : '') }, h(big ? 'h2' : 'h3', 'Handverläufe hier ablegen'), h('div', { cls: 'knopfreihe' }, button('Dateien wählen', () => inp.click(), { cls: big ? 'haupt' : 'klein', icon: 'upload' }), button('Ordner einlesen', folder, { icon: 'folder-open', cls: big ? '' : 'klein' }), button('Text einfügen', paste, { icon: 'clipboard-paste', cls: big ? '' : 'klein' })), say, inp);
  el.addEventListener('dragover', e => { e.preventDefault(); el.classList.add('drueber'); }); el.addEventListener('dragleave', () => el.classList.remove('drueber')); el.addEventListener('drop', e => { e.preventDefault(); el.classList.remove('drueber'); const f = [...e.dataTransfer.files]; if (f.length) run(f); });
  return el;
}

function welcome(root, again) {
  clear(root, head('Übersicht'), h('div', { cls: 'leerseite' }, dropzone(again, true),
    h('div', { cls: 'zweispaltig', style: { width: 'min(60rem, 100%)', 'margin-top': '1rem' } },
      h('div', { cls: 'stapel dicht' }, h('h2', { style: { 'font-size': '1.1rem' } }, 'So kommst du an deine Hände'), h('p', 'GGPoker: PokerCraft öffnen, Spielart und Zeitraum wählen und die Handverläufe herunterladen. Die Zip-Datei legst du so, wie sie ist, hier ab.'), h('p', 'PokerStars und viele andere Räume speichern Handverläufe als Textdateien in einem Ordner. Den kannst du direkt einlesen.')),
      h('div', { cls: 'stapel dicht' }, h('h2', { style: { 'font-size': '1.1rem' } }, 'Ohne eigene Hände anfangen'), [['solver', 'Einen Spot im Solver durchrechnen'], ['preflop', 'Preflop-Ranges ansehen'], ['ueben/spiel', 'Gegen den Solver spielen']].map(([p, t]) => h('p', h('a', { href: '#/' + p }, t)))))));
}

export const score = g => g.loss * g.n / (g.n + 20); // wenige Fälle zählen weniger, ein einzelner fast nichts

export default async function (root, ctx) {
  let busy = false;
  const draw = async () => {
    if (busy || !ctx.alive()) return; busy = true;
    try {
      const o = await get('overview'); if (!ctx.alive()) return;
      if (!o.hands) { welcome(root, draw); return; }
      const [g, s, l] = await Promise.all([get('graph'), get('stats'), get('leaks')]); if (!ctx.alive()) return;
      const a = s.all, per = x => 100 * x / a.n, rev = Math.max(1, a.reviewed), P = f => g.points.map(p => [p[0], f(p)]);
      const series = [{ name: 'Ergebnis', color: 'reihe1', points: P(p => p[1]), tip: 'Was wirklich herausgekommen ist' }, ...g.points.at(-1)[6] > 0 ? [{ name: 'Ohne Rake', color: 'reihe4', points: P(p => p[1] + p[6]), tip: 'Dein Ergebnis, wenn der Anbieter nichts aus deinen gewonnenen Pots nehmen würde, auch keinen Jackpot-Beitrag' }] : [], { name: 'All-in bereinigt', color: 'reihe2', points: P(p => p[2]), tip: 'Bei einem All-in zählt dein Anteil am Pot statt des Kartenglücks' }];
      if (a.reviewed > 0.95 * a.n) series.push({ name: 'Ohne deine Fehler', color: 'reihe3', points: P(p => p[2] + p[3]), tip: 'Bereinigtes Ergebnis, wenn du jeden Fehler vermieden hättest' });
      const top = [...l.groups].filter(x => x.err > 0).sort((x, y) => score(y) - score(x)).slice(0, 8);
      const leak = x => { const t = tendency(x), r = reliability(x.n); return h('button', { type: 'button', cls: 'posten', onclick: () => go('leaks?lage=' + encodeURIComponent(x.group)), title: `${int(x.err)} Fehler bei ${r.text}` }, h('span', h('b', x.group), t ? h('span', { cls: 'leise' }, ', ' + tendencyLabel(t.key, x.group).toLowerCase()) : null, x.n < 20 ? h('span', { cls: 'leise' }, `, erst ${plural(x.n, 'Fall', 'Fälle')}`) : null), h('b', { cls: 'zahl' }, num(-100 * x.loss / Math.max(1, l.hands), 1)), t ? h('span', { cls: 'rat' }, advice(x.group, t.key)) : null); };
      clear(root, head('Übersicht', { sub: o.open ? `${plural(o.open, 'Hand', 'Hände')} noch nicht ${a.reviewed + o.open > a.n ? 'neu ' : ''}bewertet` : `${plural(a.n, 'Hand', 'Hände')}, zuletzt am ${moment(o.lastTime)}` }), h('div', { cls: 'blatt b-start' },
        h('dl', { cls: 'kennzahlen' }, figure('Ergebnis', signed(per(a.net), 1), 'bb/100', `Big Blinds je 100 Hände, zusammen ${signed(a.net, 0)} bb`, a.net < 0 ? 'minus' : 'plus'), figure('All-in bereinigt', signed(per(a.ev), 1), 'bb/100', 'Bei einem All-in zählt dein Anteil am Pot statt des Kartenglücks', a.ev < 0 ? 'minus' : 'plus'),
          a.reviewed ? [figure('Durch Fehler verloren', num(100 * a.loss / rev, 1), 'bb/100', `Zusammen ${num(a.loss, 0)} bb in ${plural(a.reviewed, 'bewerteter Hand', 'bewerteten Händen')}`), figure('Fehler', num(100 * a.errors / rev, 1), 'je 100 Hände', `${plural(a.errors, 'klarer Fehler', 'klare Fehler')} insgesamt`)] : null, figure('Freiwillig im Pot', num(100 * a.vpip / a.n, 1), '%', `VPIP. Davon selbst geraist (PFR): ${num(100 * a.pfr / a.n, 1)} %`), figure('Hände', int(a.n), null, `${int(a.reviewed)} bewertet`)),
        pane('', h('div', { cls: 'titelzeile' }, h('h2', 'Verlauf in Big Blinds'), h('span', { cls: 'rechts' }, legend(series))), lineChart({ series, title: 'Verlauf in Big Blinds', unit: ' bb', fx: (v, tip) => tip ? 'Hand ' + int(v) : int(v), fy: (v, d) => num(v, d ?? 0) })),
        pane('eng', h('div', { cls: 'titelzeile' }, h('h2', 'Deine teuersten Fehler'), h('span', { cls: 'rechts klein leise', title: 'Verlust in Big Blinds je 100 Hände. Lagen mit wenigen Fällen stehen weiter unten, weil dort oft nur Zufall dahintersteckt.' }, 'bb/100')), top.length ? fitKids(h('div', { cls: 'fuellt', style: { overflow: 'hidden' } }, top.map(leak))) : h('p', { cls: 'leise' }, o.open ? 'Die Bewertung läuft noch. Sobald Fehler gefunden sind, stehen sie hier.' : 'Bisher wurde kein klarer Fehler gefunden.')),
        pane('unten', h('div', { cls: 'zweispaltig', style: { gap: '1.6rem', 'align-items': 'start' } }, dropzone(draw), h('div', h('table', h('thead', h('tr', h('th', 'Importiert'), h('th', 'Datei'), h('th', { cls: 'r' }, 'Neu'), h('th', { cls: 'r' }, 'Bekannt'))), h('tbody', o.imports.slice(0, 3).map(i => h('tr', h('td', { cls: 'zahl' }, moment(i.time)), h('td', { title: i.name, style: { 'max-width': '12rem', overflow: 'hidden', 'text-overflow': 'ellipsis', 'white-space': 'nowrap' } }, i.name), h('td', { cls: 'r' }, int(i.added)), h('td', { cls: 'r' }, int(i.known))))))))),
        pane('unten', h('h2', 'Üben'), h('p', o.due ? `${plural(o.due, 'eigene Fehlentscheidung ist', 'eigene Fehlentscheidungen sind')} heute dran.` : o.cards ? 'Für heute bist du mit deinen Fehlern fertig.' : 'Aus deinen Fehlern werden hier Übungen.'), h('div', { cls: 'knopfreihe' }, button(o.due ? 'Jetzt üben' : 'Gegen den Solver spielen', () => go(o.due ? 'ueben' : 'ueben/spiel'), { cls: 'haupt', icon: 'pencil-line' }), o.due ? button('Gegen den Solver spielen', () => go('ueben/spiel')) : null))));
    } catch (e) { fail(e); } finally { busy = false; }
  };
  clear(root, head('Übersicht'), pane('', loading()));
  await draw();
  let mark = 0; const off = onProgress((s, before) => { if ((before.running && !s.running) || (s.running && s.phase === 'hands' && Date.now() - mark > 15000)) { mark = Date.now(); if (!root.contains(document.activeElement) || !s.running) draw(); } });
  return off;
}
