// Startet das fertige Programm wie ein Benutzer und prüft es von außen, auf jedem System gleich.
// node plattform.mjs <Programm oder macOS-App> <Datei mit Händen>
import { spawn } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

const [prog, hands] = process.argv.slice(2).map(x => resolve(x)), port = 8841, B = `http://127.0.0.1:${port}/`;
if (!prog || !hands) { console.log('node plattform.mjs <Programm oder macOS-App> <Datei mit Händen>'); process.exit(2); }
const home = mkdtempSync(join(tmpdir(), 'pokersolver-')), data = join(home, 'Daten für die Prüfung'); // mit Leerzeichen und Umlaut
const wait = ms => new Promise(r => setTimeout(r, ms));
let bad = 0; const check = (name, ok, more = '') => { bad += !ok; console.log(ok ? 'ok     ' : 'FEHLER ', name, more); };
const call = async (path, opt) => { const r = await fetch(B + 'api/' + path, opt), t = await r.text(); let j; try { j = JSON.parse(t); } catch { throw new Error(`${path}: ${t.slice(0, 200)}`); } if (j.error) throw new Error(`${path}: ${j.error}`); return j; };
const get = path => call(path), post = (path, body = {}) => call(path, { method: 'POST', headers: { 'X-Pokersolver': '1' }, body: body instanceof Uint8Array ? body : JSON.stringify(body) });
const near = (a, b, tol) => Math.abs(a - b) <= tol;
const until = async (path, done, seconds = 900) => { for (const t0 = Date.now(); Date.now() - t0 < seconds * 1000; await wait(200)) { const x = await get(path); if (done(x)) return x; } throw new Error(`${path}: nach ${seconds} s nicht fertig`); };

// Startet das Programm. Eine macOS-App startet wie nach einem Doppelklick über das System.
async function start() {
  const args = ['--data', data, '--port', String(port), '--no-browser'], app = prog.endsWith('.app');
  const p = app ? spawn('open', ['-n', prog, '--args', ...args], { stdio: 'inherit' }) : spawn(prog, args, { stdio: 'inherit' });
  const run = { ended: new Promise(r => { p.on('exit', code => { run.code = code; if (!app || code) r(code); }); p.on('error', e => { run.code = e.message; r(e.message); }); }), app };
  for (let k = 0; k < 300; k++) { try { const r = await (await fetch(B + 'api/ping')).text(); if (r.includes('pokersolver')) return run; } catch {} if (run.code !== undefined && !(app && run.code === 0)) break; await wait(200); }
  throw new Error(`Das Programm startet nicht (Ende mit ${run.code}).`);
}
async function quit(run, name) {
  await post('quit'); const t0 = Date.now(); let gone = false;
  while (!gone && Date.now() - t0 < 20000) { await wait(100); gone = !existsSync(join(data, 'port.txt')); try { await fetch(B + 'api/ping'); gone = false; } catch {} }
  const code = run.app ? 0 : await Promise.race([run.ended, wait(10000).then(() => 'läuft noch')]);
  check(name, gone && code === 0, `nach ${Date.now() - t0} ms, Ende mit ${code}`);
}

try {
  let run = await start(), i = await get('info');
  console.log(`       Pokersolver ${i.version}, ${i.os}, ${i.cpu}, ${i.cores} Kerne, ${(i.memory / 2 ** 30).toFixed(1)} GB, Rechenkern ${i.kernel}`);
  check('Datenordner mit Umlaut und Leerzeichen', i.data.normalize() === data.normalize() && existsSync(join(data, 'pokersolver.db')), i.data);
  check('System erkannt', i.cores > 0 && i.memory > 2 ** 30 && i.free > 0 && i.free < i.memory && i.os === { win32: 'Windows', darwin: 'macOS', linux: 'Linux' }[process.platform]);
  const page = await (await fetch(B)).text(), files = [...page.matchAll(/(?:src|href)="\/?([^"#:]+\.[a-z0-9]+)"/g)].map(m => m[1]), got = await Promise.all(files.map(f => fetch(B + f).then(r => r.ok)));
  check('Oberfläche', page.includes('<title>') && files.length > 2 && got.every(Boolean), files.join(' '));

  const text = new Uint8Array(readFileSync(hands)), first = await post('import?name=Pr%C3%BCfung.txt', text), again = await post('import?name=Pr%C3%BCfung.txt', text);
  check('Import', first.added > 0 && first.broken === 0 && again.added === 0 && again.known === first.added, `${first.added} Hände`);
  const t0 = Date.now(); await wait(300); const a = await until('analyze', x => !x.running, 2700), o = await get('overview');
  check('Bewertung', o.reviewed === first.added && !a.failed, `${o.reviewed} Hände, ${o.withErrors} mit Fehlern, ${((Date.now() - t0) / 1000).toFixed(1)} s`);
  console.log('      ', JSON.stringify(a).slice(0, 300)); console.log('      ', JSON.stringify(o).slice(0, 300));
  const due = await get('practice/next'); check('Übung aus eigenen Fehlern', due.id > 0 && due.decision.options.length > 1, due.decision?.spot);

  // Ein Turn-Spot, auf allen Rechenkernen muss dasselbe herauskommen
  const size = [['33, 75', '60', ''], ['33, 75', '60', '']], late = [['75', '60', ''], ['75', '60', '']];
  await post('spot/start', { config: { name: '', board: 'Ks7h2d4c', pot: 5.5, stack: 97.5, rake: 0, cap: 0, oop: '99-22,AJs-A2s,K2s+,Q4s+,J6s+,T6s+,96s+,85s+,74s+,64s+,53s+,43s,AJo-A5o,KTo+,QTo+,J9o+,T9o,98o', ip: '22+,A2s+,K2s+,Q4s+,J6s+,T6s+,96s+,85s+,75s+,64s+,54s,A2o+,K8o+,Q9o+,J9o+,T9o', sizes: [size, late, late], addAllin: 1.5, forceAllin: 0.15, merge: 0.1, maxBets: 0, target: 0.25, maxIter: 1000, custom: {} } });
  const s = await until('spot/status', x => !x.running), n = await get('spot/node?path='), ev = n.players.map(p => p.ev);
  check('Solver', s.expl <= 0.25 && near(ev[0] + ev[1], 5.5, 0.01), `EV ${ev.map(x => x.toFixed(4)).join(' und ')} bb, ${s.iter} Durchläufe, ${s.seconds.toFixed(1)} s, Abstand ${s.expl.toFixed(3)} %`);
  await post('spot/save', { name: 'Prüfung Ä' }); await post('spot/close');
  const saved = (await get('spot/files')).map(f => f.name); check('Lösung gespeichert', saved.length === 1 && saved[0].normalize() === 'Prüfung Ä', saved.join());

  const e = await post('equity', { ranges: ['AKs', 'QQ'], board: '', dead: '' }); check('Equity AKs gegen QQ', near(e.sides[0].equity, 0.4605, 0.001), (e.sides[0].equity * 100).toFixed(2) + ' %');
  const ask = { config: { players: 2, depth: 10, pushFold: true } }; let pf = await post('preflop/open', ask); for (let k = 0; !pf.ready && k < 600; k++) { await wait(200); pf = await post('preflop/open', ask); }
  const push = (await get(`preflop/node?id=${pf.id}&path=`)).players[0].f.at(-1); check('Preflop: Push oder Fold mit 10 bb', near(push, 0.583, 0.005), (push * 100).toFixed(1) + ' % All-in');
  await quit(run, 'Beenden');

  run = await start(); const back = await get('overview');
  check('Nach dem Neustart ist alles noch da', back.hands === first.added && back.reviewed === first.added && back.withErrors === o.withErrors && (await get('spot/files')).length === 1);
  await quit(run, 'Beenden nach dem Neustart');
} catch (e) { check('Ablauf', false, e.stack); try { await post('quit'); } catch {} }
try { rmSync(home, { recursive: true, force: true, maxRetries: 5, retryDelay: 300 }); } catch {}
console.log(bad ? `${bad} Fehler` : 'Alles in Ordnung'); process.exit(bad ? 1 : 0);
