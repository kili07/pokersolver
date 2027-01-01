// Einstellungen: Rake und Einsatzgrößen der Bewertung, Rechenkerne, Aussehen, Daten.
import { h, clear, get, post, button, head, pane, num, int, size, select, field, check, readNum, choice, toast, ask, store, copyText, plural, dialog, fail, facts2 } from './lib.js';
import { applyLook } from './look.js';
import { card } from './cards.js';
import { poll } from './app.js';

const LICENCES = [['Archivo, Schrift (SIL Open Font License)', '/lizenzen/archivo-OFL.txt'], ['Lucide, Zeichen (ISC)', '/lizenzen/lucide-ISC.txt'], ['musl, Laufzeit für Linux (MIT)', '/lizenzen/musl-MIT.txt'], ['MinGW-w64, Laufzeit für Windows (ZPL)', '/lizenzen/mingw-w64-ZPL.txt']];

// Nur unter Linux: Eintrag im Startmenü
function menu(on) {
  const box = h('div'), set = async v => { await post('menu', { on: v }); on = v; draw(); toast(v ? 'Der Pokersolver steht jetzt im Startmenü.' : 'Aus dem Startmenü entfernt.'); };
  const draw = () => clear(box, on ? button('Aus dem Startmenü entfernen', () => set(false)) : button('Ins Startmenü eintragen', () => set(true)));
  draw(); return h('div', { cls: 'stapel dicht trenn' }, h('h2', 'Startmenü'), h('p', { cls: 'klein leise' }, 'Damit startest du das Programm wie jedes andere. Verschiebst du die Programmdatei, trage sie neu ein.'), box);
}

export default async function (root, ctx) {
  const [s, i, o] = await Promise.all([get('settings'), get('info'), get('overview')]); if (!ctx.alive()) return;
  const r = { ...s.review }, look = { theme: 'system', suits: 'vier', ...store.get('look', {}) }, saveBar = h('div', { cls: 'knopfreihe' }), sample = h('span', { cls: 'karten' }, ['As', 'Kh', 'Qd', 'Jc'].map(c => card(c))); let changed = false;
  const number = (label, k, hint, min = 0) => { const el = h('input', { type: 'text', inputmode: 'decimal', value: num(r[k], 2, 0) }); el.addEventListener('input', () => { const v = readNum(el.value), ok = v >= min; el.setAttribute('aria-invalid', String(!ok)); if (ok) { r[k] = v; changed = true; drawSave(); } }); return field(label, el, hint); };
  const save = async again => { await post('settings', { review: r }); changed = false; if (again) { await post('analyze/reset', { all: true }); await post('analyze/start'); poll(); toast('Gespeichert. Alle Hände werden neu bewertet.'); } else toast('Gespeichert. Gilt für neue Hände.'); drawSave(); };
  const drawSave = () => clear(saveBar, button(o.hands ? 'Speichern und neu bewerten' : 'Speichern', () => save(o.hands > 0), { cls: 'haupt', disabled: !changed }), o.hands ? button('Nur für neue Hände', () => save(false), { disabled: !changed }) : null);
  const threads = [[0, `Automatisch (${plural(i.cores, 'Kern', 'Kerne')})`], ...Array.from({ length: i.cpuThreads }, (_, k) => [k + 1, plural(k + 1, 'Thread', 'Threads')])], pair = (...k) => h('div', { cls: 'zweispaltig', style: { gap: '.7rem' } }, k), paint = () => { store.set('look', look); applyLook(look); };
  drawSave();
  clear(root, head('Einstellungen'), h('div', { cls: 'blatt b-einst' },
    pane('', h('h2', 'Bewertung deiner Hände'), h('p', 'Der Rake entscheidet mit, welche Hände sich lohnen. Die Vorgabe passt zu GGPoker auf kleinen Limits.'),
      pair(number('Rake in Prozent', 'rake'), number('Höchstens in bb', 'cap', '0 = ohne Grenze')), pair(number('Fester Abzug in bb', 'drop', 'zum Beispiel Jackpot'), number('Abzug ab Pot in bb', 'dropFrom')), pair(number('Übliche Eröffnung in bb', 'open', null, 2), number('Eröffnung im SB in bb', 'openSb', null, 2)), saveBar,
      h('p', { cls: 'klein leise' }, 'Nach einer Änderung werden die Preflop-Lösungen neu gerechnet. Das dauert einmalig einige Minuten. Turnierhände rechnen immer ohne Rake.')),
    pane('', h('h2', 'Aussehen'), h('div', { cls: 'feld' }, h('span', 'Farben'), choice([['system', 'Wie das System'], ['hell', 'Hell'], ['dunkel', 'Dunkel']], look.theme, v => { look.theme = v; paint(); }, 'Farben', 'breit')), h('div', { cls: 'feld' }, h('span', { cls: 'leiste' }, 'Karten ', sample), choice([['vier', 'Vier Farben'], ['zwei', 'Zwei Farben']], look.suits, v => { look.suits = v; paint(); }, 'Kartenfarben', 'breit')),
      h('div', { cls: 'stapel trenn' }, h('h2', 'Rechnen'), field('Rechenleistung', select(threads, s.threads, async v => { try { await post('settings', { threads: +v }); toast('Gespeichert. Gilt ab der nächsten Rechnung.'); } catch (e) { fail(e); } }), 'Weniger Threads halten den Rechner für anderes frei.'), check('Neue Hände nach dem Import sofort bewerten', s.auto, v => post('settings', { auto: v }).catch(fail))), i.menu >= 0 ? menu(i.menu === 1) : null),
    pane('', h('h2', 'Deine Daten'), h('p', `${plural(o.hands, 'Hand', 'Hände')} gespeichert, ${int(o.reviewed)} bewertet. Alles bleibt auf diesem Rechner, das Programm schickt nichts ins Internet.`), h('div', { cls: 'leiste' }, h('code', { cls: 'dehnbar umbruch' }, i.data), button('', () => copyText(i.data), { cls: 'klein still nur-icon', icon: 'copy', label: 'Ordner kopieren' })),
      o.hands ? h('div', { cls: 'knopfreihe' }, button('Alle neu bewerten', async () => { if (await ask('Alle Hände neu bewerten?', 'Die bisherigen Urteile werden ersetzt. Dein Übungsfortschritt bleibt.', 'Neu bewerten')) { await post('analyze/reset', { all: true }); await post('analyze/start'); poll(); toast('Die Bewertung läuft.'); } }, { icon: 'refresh-cw' }), button('Alle Hände löschen', async () => { if (await ask('Wirklich alle Hände löschen?', `${plural(o.hands, 'Hand', 'Hände')} und alle Bewertungen werden entfernt. Das lässt sich nicht rückgängig machen. Deine Handverlauf-Dateien bleiben, wo sie sind.`, 'Alles löschen', true)) { await post('hands/delete', undefined, { alle: 1 }); toast('Alle Hände gelöscht'); location.reload(); } }, { cls: 'gefahr', icon: 'trash-2' })) : null,
      h('div', { cls: 'stapel trenn' }, h('h2', 'Über das Programm'), facts2([['Version', i.version], ['System', i.os], ['Prozessor', i.cpu], ['Rechenkern', i.kernel === 'AVX2' ? 'AVX2, schnell' : i.kernel], ['Arbeitsspeicher', `${size(i.memory)}, frei ${size(i.free)}`]]), h('p', { cls: 'klein leise' }, 'Verwendet: SQLite (gemeinfrei), ', LICENCES.map(([t, u], k) => [k ? ', ' : '', h('button', { type: 'button', cls: 'link', onclick: async () => { const x = await (await fetch(u)).text(); dialog(t, h('pre', { cls: 'klein', style: { 'white-space': 'pre-wrap', 'max-height': '60dvh', overflow: 'auto' } }, x), { width: '48rem' }); } }, t)]), '.')))));
}
