// Erklärungen in Worten. Jeder Satz stützt sich auf Zahlen der Entscheidung.
import { num, pct } from './lib.js';
import { actionName } from './cards.js';

export const STREET = ['Preflop', 'Flop', 'Turn', 'River'];
const side = o => o.kind === 'fold' ? 0 : o.kind === 'check' || o.kind === 'call' ? 1 : 2;
const noun = o => o.kind === 'fold' ? 'Fold' : o.kind === 'check' ? 'Check' : o.kind === 'call' ? 'Call' : o.kind === 'bet' ? 'Bet' : 'Raise';
const bbs = x => num(x, Math.abs(x) < 0.1 ? 2 : 1) + ' bb';

export const potOdds = d => d.call > 0 ? Math.min(d.call, d.stack) / (d.pot + Math.min(d.call, d.stack)) : 0;

export function solverLine(d) {
  const l = d.options.filter(o => o.f >= 0.03).sort((a, b) => b.f - a.f);
  if (!l.length) return '';
  const name = o => actionName(o, { pot: d.street ? d.pot : 0 });
  if (l[0].f > 0.97) return `Der Solver spielt hier immer ${name(l[0])}.`;
  const t = l.slice(0, 3).map(o => `${name(o)} (${pct(o.f)})`);
  return `Der Solver mischt: ${t.length > 1 ? t.slice(0, -1).join(', ') + ' und ' + t.at(-1) : t[0]}.`;
}

// Handstärke und Draw im Dativ, Reihenfolge wie MADE und DRAW in decision.js
const MADE_MIT = ['dieser Hand', 'Ass hoch', 'einem schwachen Paar', 'einem mittleren Paar', 'Top Pair', 'Top Pair', 'einem Overpair', 'zwei Paaren', 'Trips', 'einem Set', 'einer Straße', 'einem Flush', 'einem Full House', 'einem Vierling', 'einem Straight Flush'];
const DRAW_MIT = ['dieser Hand', 'einem Backdoor-Flushdraw', 'einem Gutshot', 'einem offenen Straßendraw', 'einem Flushdraw', 'einem Nut-Flushdraw', 'einem Kombi-Draw'];
const PAIR = { 2: 'Ein schwaches Paar', 3: 'Ein mittleres Paar', 4: 'Top Pair', 5: 'Top Pair' };

function why(d, p, b) {
  const s = side(p), t = side(b), post = d.street > 0, river = d.street === 3, two = d.players <= 2, eq = two ? d.eq : undefined, need = potOdds(d), out = [];
  const made = d.made ?? 0, strong = made >= 5, draw = !river && d.draw >= 3, ahead = eq !== undefined ? eq >= 0.5 : made >= 4; // "vorn" nur, wenn die Equity es hergibt
  const attack = `Mit ${DRAW_MIT[d.draw]} ist Angriff besser: Der Gegner foldet oft, und wenn nicht, kannst du noch treffen.`;
  if (post && d.call > 0 && eq !== undefined) {
    out.push(`Für den Call brauchst du ${pct(need)} Equity. Deine Hand hat gegen die Range des Gegners ${pct(eq)}.`);
    if (s === 0 && t === 1) out.push(eq >= need ? 'Das reicht für einen Call.' : !river ? 'Das ist allein etwas zu wenig. Weil du aber noch Geld gewinnen kannst, wenn du triffst, lohnt sich der Call trotzdem.' : '');
    if (s === 1 && t === 0) out.push(eq < need ? 'Das reicht nicht.' : !river ? 'Auf dem Papier reicht das. Du musst aber damit rechnen, auf den nächsten Straßen noch einmal zahlen oder aufgeben zu müssen.' : '');
  }
  if (s === 1 && t === 2) {
    if (!post) out.push(d.call > 0 ? 'Mit dieser Hand bringt ein Raise mehr: Du gewinnst den Pot oft sofort und spielst sonst um einen größeren Pot.' : 'Wer hier limpt, gibt dem Gegner billig einen Flop. Ein Raise gewinnt oft schon die Blinds.');
    else if (strong && ahead) out.push(`Mit ${MADE_MIT[made]} willst du mehr Geld im Pot haben, solange schlechtere Hände noch mitgehen.`);
    else if (draw) out.push(attack);
    else if (!ahead) out.push('Beim Showdown gewinnt deine Hand zu selten. Druck machen lässt bessere Hände folden.');
    else if (river) out.push('Deine Hand ist oft genug vorn. Lass schlechtere Hände noch einmal zahlen.');
    else out.push(`Deine Hand ist jetzt meist vorn, aber verwundbar. ${d.call > 0 ? 'Ein Raise lässt schlechtere Hände mehr zahlen.' : 'Ein Einsatz lässt schlechtere Hände zahlen und nimmt dem Gegner freie Karten.'}`);
  }
  if (s === 2 && t === 1) {
    if (!post) out.push(d.call > 0 ? 'Ein Raise macht den Pot groß und vertreibt vor allem Hände, die du schlägst. Der Call behält sie im Spiel.' : 'Ein Raise ist hier zu teuer für das, was er gewinnt.');
    else if (b.kind === 'call') out.push(ahead ? 'Der Call hält Bluffs und schlechtere Hände im Pot, die auf einen Raise folden.' : draw ? `Mit ${DRAW_MIT[d.draw]} ist der Call besser: Erhöht der Gegner noch einmal, musst du oft aufgeben, bevor du triffst.` : 'Auf einen Raise folden bessere Hände zu selten, und schlechtere gehen kaum mit.');
    else if (PAIR[made]) out.push(`${PAIR[made]} hat Showdown-Wert. Bei einem Einsatz gehen aber vor allem bessere Hände mit.`);
    else if (strong) out.push('Wer mit jeder starken Hand setzt, ist nach einem Check immer schwach. Deshalb checkt der Solver auch starke Hände.');
    else if (draw) out.push(`Mit ${DRAW_MIT[d.draw]} ist ein Check besser: Setzt du, kann dich ein Raise vertreiben, bevor du triffst.`);
    else if (ahead) out.push('Deine Hand ist oft vorn. Auf einen Einsatz folden aber die schlechteren Hände, und die besseren gehen mit.');
    else out.push(`Der Bluff klappt hier zu selten. ${river ? 'Bessere Bluffs halten eine Karte, die dem Gegner für seine guten Calls fehlt.' : 'Bessere Bluffs haben mehr Karten, die sie retten.'}`);
  }
  if (s === 2 && t === 0) out.push(post ? 'Gegen diese Aktion ist die Range des Gegners zu stark, um noch einmal zu erhöhen.' : 'Die Hand ist zu schwach für diesen Raise. Fold ist hier kein Verlust.');
  if (s === 0 && t === 2) {
    if (!post) out.push('Die Hand ist stark genug, um selbst zu erhöhen.');
    else if (ahead) out.push(`Mit ${MADE_MIT[made]} liegst du meist vorn. Ein Raise bringt mehr Geld in den Pot, solange schlechtere Hände mitgehen.`);
    else if (draw) out.push(attack);
    else out.push(eq >= need ? 'Ein Raise lässt oft bessere Hände folden. Das bringt hier mehr als ein Call.' : 'Zum Callen ist die Hand zu schwach. Als Bluff-Raise eignet sie sich, weil oft bessere Hände folden.');
  }
  if (!post && s === 0 && t === 1) out.push(`Du bekommst einen guten Preis: ${bbs(d.call)} zahlen für einen Pot von ${bbs(d.pot)}.`);
  if (!post && s === 1 && t === 0) out.push('Die Hand sieht spielbar aus, verliert hier auf Dauer aber mehr als sie gewinnt.');
  if (s === 2 && t === 2) { const m = p.to > b.to; out.push(`Angreifen ist richtig, nur die Größe passt nicht: ${m ? 'kleiner' : 'größer'} ist hier besser (${actionName(b, { pot: post ? d.pot : 0 })}).`); }
  return out.filter(Boolean);
}

// Liefert ganze Sätze zur gespielten Aktion
export function explain(d, you = true) {
  const p = d.options[d.played], b = d.options[d.best];
  if (!p || !b) return ['Für diese Stelle gibt es keine Bewertung.'];
  const out = [solverLine(d)];
  if (d.verdict === 0) { if (d.played !== d.best && d.loss > 0.005) out.push(`Dein${p.kind === 'bet' ? 'e' : ''} ${noun(p)} ist gleichwertig, der Unterschied liegt bei ${bbs(d.loss)}.`); }
  else {
    out.push(`${you ? 'Dein' : p.kind === 'bet' ? 'Di' : 'Der'}${p.kind === 'bet' ? 'e' : ''} ${noun(p)} ist im Schnitt ${bbs(d.loss)} schlechter als ${side(p) === 2 && side(b) === 2 ? actionName(b) : (b.kind === 'bet' ? 'die ' : 'der ') + noun(b)}${d.street && d.pot > 0 ? `, das sind ${pct(d.loss / d.pot)} vom Pot` : ''}.`);
    out.push(...why(d, p, b));
  }
  if (d.quality === 0 && d.street) out.push('Bei drei und mehr Spielern rechnet der Solver gröber. Nimm das Ergebnis als Richtung, nicht als genaue Zahl.');
  return out.filter(Boolean);
}

// ---- Leaks ---------------------------------------------------------------------
export function tendency(g) {
  const list = [['overfold', g.overfold], ['overcall', g.overcall], ['passive', g.passive], ['overraise', g.overraise], ['size', g.size]].sort((a, b) => b[1] - a[1]);
  if (!g.err || !list[0][1]) return null;
  return { key: list[0][0], share: list[0][1] / g.err, count: list[0][1] };
}
const LABEL = { overfold: 'Du foldest zu oft', overcall: 'Du callst zu oft', passive: 'Du spielst zu passiv', overraise: 'Du setzt zu viel', size: 'Deine Größen passen nicht' };
const PRE = { // vor dem Flop heißt dieselbe Richtung je nach Lage etwas anderes
  'Preflop eröffnen': { overcall: ['Du limpst zu oft', 'Eröffne mit einem Raise oder folde. Ein Limp gibt den Gegnern billig einen Flop und gewinnt die Blinds nie sofort.'], passive: ['Du limpst statt zu raisen', 'Was gut genug zum Spielen ist, ist gut genug für einen Raise.'], overraise: ['Du eröffnest zu viel', 'Spiel in früher Position enger. Je mehr Spieler noch kommen, desto öfter hat einer eine bessere Hand.'], overfold: ['Du eröffnest zu selten', 'Eröffne in später Position mehr Hände, vor allem am BTN. Oft folden beide Blinds.'] },
  'Preflop gegen Limp': { overcall: ['Du limpst zu oft mit', 'Isoliere gute Hände mit einem Raise und lege schwache weg, statt mitzulimpen.'], passive: ['Du raist Limper zu selten', 'Ein Raise gegen Limper bringt dich oft allein und in Position in den Pot.'] },
  'Preflop gegen 3-Bet': { overcall: ['Du callst zu oft', 'Viele Hände, die du eröffnest, sind gegen eine 3-Bet zu schwach. Ohne Position gilt das noch mehr.'], overfold: ['Du foldest zu oft', 'Wer gegen 3-Bets fast immer foldet, macht jede 3-Bet profitabel. Verteidige Paare, suited Broadways und starke Asse.'] },
  'Preflop kalt gegen 3-Bet': { overcall: ['Du callst zu oft', 'Zwischen Raise und 3-Bet spielst du am besten nur sehr starke Hände, und die meist als 4-Bet.'] },
  'Preflop gegen 4-Bet': { overcall: ['Du callst zu oft', 'Eine 4-Bet zeigt meist große Paare und AK. Calle nur, was dagegen gut dasteht.'] },
};
export const tendencyLabel = (k, group) => PRE[group]?.[k]?.[0] || LABEL[k] || '';
export function advice(group, key) {
  const pre = group.startsWith('Preflop'), facing = group.includes('gegen Bet') || group.includes('gegen Raise');
  const A = {
    overfold: pre ? 'Achte auf den Preis. Gegen kleine Raises lohnen sich aus dem Big Blind viele Hände, die du sonst weglegst.' : 'Vergleiche vor jedem Fold die nötige Equity mit deiner Hand. Gegen ein halbes Pot-Bet reichen 25 %.',
    overcall: pre ? 'Lege Hände weg, die oft dominiert sind, zum Beispiel schwache Asse und offsuit Broadways gegen frühe Raises.' : 'Frage dich vor dem Call, welche schlechteren Hände der Gegner so spielt. Fällt dir kaum eine ein, folde.',
    passive: pre ? 'Wenn die Hand gut genug zum Spielen ist, ist ein Raise oft besser als ein Call oder Limp.' : facing ? 'Raise mehr: starke Hände für den Wert, dazu Draws als Semi-Bluff.' : 'Setze öfter selbst: starke Hände für den Wert, dazu Draws als Bluff.',
    overraise: pre ? 'Erhöhe seltener mit mittleren Händen. Sie gewinnen selten den großen Pot, den ein Raise aufbaut.' : 'Checke öfter mit mittelstarken Händen. Sie gewinnen beim Showdown, werden aber selten von schlechteren bezahlt.',
    size: 'Die Richtung stimmt. Lerne für diese Lage eine Standardgröße und weiche nur mit gutem Grund ab.',
  };
  return PRE[group]?.[key]?.[1] || A[key] || '';
}
export function reliability(n) { return n < 20 ? { key: 0, text: `erst ${num(n, 0)} ${n === 1 ? 'Fall' : 'Fällen'}, noch nicht aussagekräftig` } : n < 50 ? { key: 1, text: `${num(n, 0)} Fällen, erste Tendenz` } : { key: 2, text: `${num(n, 0)} Fällen, belastbar` }; }
