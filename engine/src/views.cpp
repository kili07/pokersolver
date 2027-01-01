#include "views.hpp"
#include "classify.hpp"

namespace ps {

const char *actionName(ActKind k) {
  switch (k) { case ActKind::Fold: return "fold"; case ActKind::Check: return "check"; case ActKind::Call: return "call"; case ActKind::Bet: return "bet"; case ActKind::Raise: return "raise"; default: return ""; }
}

void optionJson(JsonOut &o, const Option &x) {
  o.obj().kv("kind", actionName(x.act.kind)).kv("to", x.act.to).kv("ev", x.ev, 4).kv("f", x.freq, 3);
  if (x.act.allin) o.kv("allin", true);
  if (x.played) o.kv("played", true);
  o.end();
}

void decisionJson(JsonOut &o, const Decision &d) {
  o.obj().kv("i", d.index).kv("street", d.street).kv("spot", d.spot).kv("group", d.group).kv("pot", d.pot, 4).kv("call", d.toCall, 4).kv("put", d.put, 4).kv("stack", d.stack, 5).kv("players", d.players).kv("ip", d.ip)
      .kv("verdict", int(d.verdict)).kv("quality", d.quality).kv("loss", d.loss, 4).kv("played", d.playedAt).kv("best", d.bestAt).kv("limit", d.limit, 3);
  if (d.equity >= 0) o.kv("eq", d.equity, 3);
  if (d.made >= 0) o.kv("made", d.made).kv("draw", d.draw).kv("madeName", MADE_NAMES[d.made]).kv("drawName", DRAW_NAMES[d.draw]);
  if (!d.villain.empty()) o.kv("villain", d.villain);
  o.key("options").arr(); for (auto &x : d.options) optionJson(o, x); o.endArr().end();
}

std::string reviewJson(const HandReview &r) {
  JsonOut o; o.obj().kv("loss", r.loss, 4).kv("net", r.net, 6).kv("ev", r.evNet, 6);
  if (!r.note.empty()) o.kv("note", r.note);
  o.key("decisions").arr(); for (auto &d : r.decisions) decisionJson(o, d); o.endArr().end();
  return o.s;
}

std::string handJson(const Hand &h) {
  static const char *const AN[] = {"ante", "sb", "bb", "straddle", "dead", "fold", "check", "call", "bet", "raise"};
  const double b = h.bb > 0 ? h.bb : 1;
  JsonOut o;
  o.obj().kv("room", h.room).kv("hid", h.id).kv("table", h.table).kv("game", h.game).kv("cur", h.currency).kv("time", h.time).kv("tourn", h.tournament).kv("tourney", h.tourney)
      .kv("sb", h.sb, 9).kv("bb", h.bb, 9).kv("ante", h.ante / b).kv("button", h.button).kv("hero", h.hero).kv("pot", h.pot / b).kv("rake", h.rake / b).kv("jackpot", h.jackpot / b).kv("note", h.note);
  o.key("players").arr();
  for (auto &p : h.players) {
    o.obj().kv("name", p.name).kv("pos", p.pos).kv("seat", p.seat).kv("order", p.order).kv("stack", p.stack / b).kv("net", p.net() / b).kv("won", p.won / b).kv("extra", p.extra / b).kv("folded", p.folded);
    if (p.cards[0] >= 0) o.key("cards").arr().val(cardStr(p.cards[0])).val(cardStr(p.cards[1])).endArr();
    o.end();
  }
  o.endArr().key("acts").arr();
  for (auto &a : h.acts) { o.obj().kv("s", int(a.street)).kv("p", int(a.player)).kv("a", AN[int(a.act)]).kv("add", a.add / b).kv("to", a.to / b); if (a.allin) o.kv("allin", true); o.end(); }
  o.endArr().key("board").arr(); for (int c : h.board) o.val(cardStr(c)); o.endArr();
  o.key("more").arr(); for (auto &m : h.more) { o.arr(); for (int c : m) o.val(cardStr(c)); o.endArr(); } o.endArr().end();
  return o.s;
}

std::string quickRanges(const Quick &Q, int nd, int hi, const std::vector<std::string> &names) {
  const QNode &x = Q.tree[nd];
  JsonOut o; o.obj().key("board").arr(); for (int c : Q.cfg.board) o.val(cardStr(c)); o.endArr();
  o.key("actions").arr(); for (int a = 0; a < x.nAct; a++) { const Act &k = Q.tree[x.first + a].act; o.obj().kv("kind", actionName(k.kind)).kv("to", k.to).kv("allin", k.allin).end(); } o.endArr();
  o.key("players").arr();
  auto one = [&](int p) {
    const auto re = Q.reachAt(p, nd); std::vector<int> hs; float mx = 0;
    for (int g = 0; g < Q.M[p]; g++) mx = std::max(mx, re[g]);
    for (int g = 0; g < Q.M[p]; g++) if (re[g] > 2e-3f * mx) hs.push_back(g);
    o.obj().kv("name", names[p]).kv("hero", p == hi);
    o.key("c").arr(); for (int g : hs) o.val(int(Q.combo[p][g])); o.endArr();
    o.key("w").arr(); for (int g : hs) o.val(mx > 0 ? re[g] / mx : 0.f, 3); o.endArr();
    if (p == hi) {
      const auto &V = Q.values[nd]; const int H = Q.H[p], A = x.nAct;
      o.key("s").arr(); for (int a = 0; a < A; a++) { o.arr(); for (int g : hs) o.val(V.sigma[size_t(a) * H + g], 3); o.endArr(); } o.endArr();
      o.key("e").arr(); for (int a = 0; a < A; a++) { o.arr(); for (int g : hs) if (V.mass[g] > 0) o.val(V.ev[size_t(a) * H + g], 4); else o.null(); o.endArr(); } o.endArr();
      o.key("m").arr(); std::string dr; for (size_t k = 0; k < hs.size(); k++) { const int c = Q.combo[p][hs[k]]; HandKind hk = classify(Q.cfg.board, COMBO.c1[c], COMBO.c2[c]); o.val(int(hk.made)); dr += (k ? "," : "") + std::to_string(int(hk.draw)); } o.endArr();
      o.key("d").raw("[" + dr + "]");
      o.key("f").arr(); for (int a = 0; a < A; a++) { double f = 0, m = 0; for (int g : hs) { f += double(re[g]) * V.sigma[size_t(a) * H + g]; m += re[g]; } o.val(m > 0 ? f / m : 0.0, 4); } o.endArr();
    }
    o.end();
  };
  one(hi); for (int p = 0; p < Q.n; p++) if (p != hi && (x.active >> p & 1)) one(p);
  o.endArr().end();
  return o.s;
}

static void classes(JsonOut &o, const char *k, const ClassRange &r) { float m = 0; for (float x : r) m = std::max(m, x); o.key(k).arr(); for (float x : r) o.val(m > 0 ? x / m : 0.f, 3); o.endArr(); }

static void preflopStrategy(JsonOut &o, const Preflop &P, int node) {
  const PfNode &x = P.t[node];
  o.key("s").arr(); for (int a = 0; a < x.nAct; a++) { o.arr(); for (int h = 0; h < NCLASS; h++) o.val(P.freq(node, a, h), 3); o.endArr(); } o.endArr();
  o.key("e").arr(); for (int a = 0; a < x.nAct; a++) { o.arr(); for (int h = 0; h < NCLASS; h++) o.val(P.ev(node, a, h) + x.put[x.player], 4); o.endArr(); } o.endArr();
}
static void preflopActions(JsonOut &o, const Preflop &P, int node) {
  const PfNode &x = P.t[node];
  o.key("actions").arr(); for (int a = 0; a < x.nAct; a++) { const Act &k = P.t[x.first + a].act; o.obj().kv("kind", actionName(k.kind)).kv("to", k.to).kv("allin", k.allin).end(); } o.endArr();
}

std::string preflopRanges(const PreView &v, const std::string &heroName) {
  JsonOut o; o.obj().kv("classes", true);
  o.key("actions").arr(); for (auto &k : v.actions) o.obj().kv("kind", actionName(k.kind)).kv("to", k.to).kv("allin", k.allin).end(); o.endArr();
  o.key("players").arr().obj().kv("name", heroName).kv("hero", true); classes(o, "w", v.hero);
  o.key("s").arr(); for (auto &r : v.freq) { o.arr(); for (float x : r) o.val(x, 3); o.endArr(); } o.endArr();
  o.key("e").arr(); for (auto &r : v.ev) { o.arr(); for (float x : r) o.val(x, 4); o.endArr(); } o.endArr();
  o.end();
  for (auto &x : v.others) { o.obj().kv("name", x.first); classes(o, "w", x.second); o.end(); }
  o.endArr().end();
  return o.s;
}

std::string preflopNodeJson(const Preflop &P, int node, const std::vector<int> &path) {
  const PfNode &x = P.t[node]; const int n = P.cfg.n;
  JsonOut o; static const char *const KN[] = {"action", "fold", "flop", "allin"};
  float pot = 0; for (int i = 0; i < n; i++) pot += x.put[i];
  o.obj().kv("kind", KN[int(x.kind)]).kv("player", int(x.player)).kv("prob", P.reachProb(node)).kv("pot", pot).kv("n", n);
  o.key("path").arr(); for (int a : path) o.val(a); o.endArr();
  // Weg mit Namen
  o.key("line").arr();
  { int nd = 0; for (int a : path) { const PfNode &y = P.t[nd]; const Act &k = P.t[y.first + a].act; o.obj().kv("pos", P.pos(y.player)).kv("kind", actionName(k.kind)).kv("to", k.to).kv("allin", k.allin).end(); nd = y.first + a; } }
  o.endArr();
  // Ranges aller Spieler aus dem Weg
  std::vector<ClassRange> w(n); for (auto &r : w) r.fill(1);
  { int nd = 0; for (int a : path) { const PfNode &y = P.t[nd]; for (int h = 0; h < NCLASS; h++) w[y.player][h] *= P.freq(nd, a, h); nd = y.first + a; } }
  if (x.kind == PfKind::Act) preflopActions(o, P, node);
  o.key("players").arr();
  for (int i = 0; i < n; i++) {
    double combos = 0; for (int h = 0; h < NCLASS; h++) combos += double(w[i][h]) * COMBO.clsCount[h];
    o.obj().kv("pos", P.pos(i)).kv("stack", P.cfg.stack[i]).kv("put", x.put[i]).kv("bet", P.bet(x, i)).kv("folded", bool(x.folded >> i & 1)).kv("allin", bool(x.allin >> i & 1)).kv("value", P.value(i), 4).kv("combos", combos);
    o.list("w", w[i], 3);
    if (x.kind == PfKind::Act && i == x.player) {
      preflopStrategy(o, P, node);
      o.key("f").arr(); for (int a = 0; a < x.nAct; a++) { double f = 0; for (int h = 0; h < NCLASS; h++) f += double(w[i][h]) * COMBO.clsCount[h] * P.freq(node, a, h); o.val(combos > 0 ? f / combos : 0.0, 4); } o.endArr();
    }
    o.end();
  }
  o.endArr().end();
  return o.s;
}

} // namespace ps
