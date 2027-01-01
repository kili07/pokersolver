#include "review.hpp"
#include "classify.hpp"
#include "equity.hpp"
#include "platform.hpp"

namespace ps {

float errorLimit(int street, float pot) {
  // Unter dieser Grenze liegt der Unterschied im Rahmen der Rechengenauigkeit
  static const float rel[4] = {0.f, 0.03f, 0.022f, 0.012f};
  if (street == 0) return 0.2f; // das Modell für die Werte nach dem Flop ist gröber
  return std::max(0.1f, rel[street] * pot);
}

// ---- Preflop-Lösungen --------------------------------------------------------
PfConfig PreflopBook::standard(int n, float stack, const ReviewSettings &s, float ante, float sb) {
  PfConfig c;
  c.n = n; c.stack.assign(n, stack);
  c.sb = sb; c.ante = ante;
  c.rake = s.rake; c.rakeCap = s.rakeCap; c.dropFrom = s.dropFrom; c.drop = s.drop;
  const bool shallow = stack <= 30;
  c.open = c.openBtn = shallow ? 2.2f : s.open; c.openSb = shallow ? 2.5f : s.openSb;
  if (n >= 8) { c.maxLimp = 2; c.maxFlop = 2; }
  else if (n == 7) c.maxLimp = 2;
  c.iterations = n >= 7 ? 500 : n == 6 ? 700 : n == 5 ? 900 : n == 4 ? 1500 : 3000;
  return c;
}

float PreflopBook::depthFor(float bb) {
  static const float D[] = {8, 12, 16, 20, 30, 45, 70, 100, 150, 220};
  float best = 100, bd = 1e9f;
  for (float d : D) { float x = std::fabs(std::log(std::max(1.f, bb) / d)); if (x < bd) { bd = x; best = d; } }
  return best;
}

std::string PreflopBook::fileOf(const PfConfig &c) const {
  uint64_t h = 1469598103934665603ull;
  for (char ch : c.key()) { h ^= uint8_t(ch); h *= 1099511628211ull; }
  char b[64]; std::snprintf(b, sizeof b, "/pf_%d_%g_%016llx.bin", c.n, double(c.stack[0]), static_cast<unsigned long long>(h));
  return dir_ + b;
}

bool PreflopBook::has(const PfConfig &c) {
  { std::lock_guard<std::mutex> g(m_); if (mem_.count(c.key())) return true; }
  return fileExists(fileOf(c));
}

std::shared_ptr<const Preflop> PreflopBook::get(const PfConfig &c, Pool &pool, const Progress &p) {
  const std::string key = c.key();
  auto look = [&]() -> std::shared_ptr<const Preflop> {
    std::lock_guard<std::mutex> g(m_);
    auto it = mem_.find(key);
    if (it == mem_.end()) return nullptr;
    it->second.used = ++clock_; return it->second.p;
  };
  if (auto x = look()) return x;
  std::lock_guard<std::mutex> one(solve_); // immer nur eine Rechnung zugleich
  if (auto x = look()) return x;
  auto s = std::make_shared<Preflop>(c);
  if (!s->load(fileOf(c))) { s->solve(pool, p); s->save(fileOf(c)); }
  std::lock_guard<std::mutex> g(m_);
  mem_[key] = {s, ++clock_};
  for (;;) { // die am längsten unbenutzten vergessen
    size_t sum = 0; auto old = mem_.end();
    for (auto it = mem_.begin(); it != mem_.end(); ++it) { sum += it->second.p->kept(); if (it->first != key && (old == mem_.end() || it->second.used < old->second.used)) old = it; }
    if (sum < (size_t(400) << 20) || old == mem_.end()) break;
    mem_.erase(old);
  }
  return s;
}

// ---- Hilfen ------------------------------------------------------------------
static Act toAct(const HAction &a, double bb) {
  Act x; x.allin = a.allin; x.to = float(a.to / bb);
  switch (a.act) {
  case HAct::Fold: x.kind = ActKind::Fold; break;
  case HAct::Check: x.kind = ActKind::Check; break;
  case HAct::Call: x.kind = ActKind::Call; break;
  case HAct::Bet: x.kind = ActKind::Bet; break;
  case HAct::Raise: x.kind = ActKind::Raise; break;
  default: x.kind = ActKind::None;
  }
  return x;
}
static bool isBlind(HAct a) { return a == HAct::Ante || a == HAct::SmallBlind || a == HAct::BigBlind || a == HAct::Straddle || a == HAct::DeadBlind; }

// Wirksame Stacks in bb: je eigener Entscheidung vor dem Flop, dazu einer für die Ranges am Flop (index = -1)
struct Depth { int index; float bb; };
static std::vector<Depth> depthsFor(const Hand &h) {
  std::vector<Depth> out;
  const int n = int(h.players.size()), me = h.hero;
  std::vector<bool> folded(n, false), in(n, false);
  int raiser = -1, raises = 0; float last = 100;
  auto against = [&](auto &&who) { double m = 0; for (int p = 0; p < n; p++) if (p != me && !folded[p] && who(p)) m = std::max(m, h.players[p].stack); return float(std::min(h.players[me].stack, m) / h.bb); };
  for (size_t i = 0; i < h.acts.size() && h.acts[i].street == 0; i++) {
    const HAction &a = h.acts[i];
    if (isBlind(a.act)) continue;
    if (a.player == me) {
      // Ohne Raise zählt jeder, der noch kommt; sonst der Raiser und wer mitgegangen ist
      last = raises == 0 ? against([](int) { return true; }) : against([&](int p) { return p == raiser || in[p]; });
      out.push_back({int(i), last});
    }
    if (a.act == HAct::Fold) folded[a.player] = true;
    if (a.act == HAct::Raise || a.act == HAct::Bet) { raises++; raiser = a.player; std::fill(in.begin(), in.end(), false); }
    if (a.act == HAct::Call && raises) in[a.player] = true;
  }
  if (h.board.size() >= 3 && !folded[me]) { const float f = against([](int) { return true; }); out.push_back({-1, f > 0 ? f : last}); }
  return out;
}

static bool usable(const Hand &h) { const int n = int(h.players.size()); return h.hero >= 0 && n >= 2 && n <= PF_MAXP && h.bb > 0; }
static PfConfig configFor(const Hand &h, const ReviewSettings &s, float bb) {
  PfConfig c = PreflopBook::standard(int(h.players.size()), PreflopBook::depthFor(bb), s, float(std::round(h.ante / h.bb * 100) / 100), h.sb > 0 ? float(std::round(h.sb / h.bb * 100) / 100) : 0.5f);
  if (h.tournament) { c.rake = 0; c.drop = 0; c.dropFrom = 0; }
  return c;
}
std::vector<PfConfig> preflopConfigsFor(const Hand &h, const ReviewSettings &s) {
  std::vector<PfConfig> out; if (!usable(h)) return out;
  std::vector<float> seen;
  auto ds = depthsFor(h); if (ds.empty()) ds.push_back({0, float(h.players[h.hero].stack / h.bb)});
  for (auto &d : ds) { const float x = PreflopBook::depthFor(d.bb); if (std::find(seen.begin(), seen.end(), x) == seen.end()) { seen.push_back(x); out.push_back(configFor(h, s, d.bb)); } }
  return out;
}

double rakePaid(const Hand &h) {
  if (h.hero < 0 || !h.ok || h.tournament || h.bb <= 0) return 0; // im Turnier steckt der Rake im Buy-in
  double paid = 0; for (auto &p : h.players) paid += p.won;
  const HPlayer &H = h.players[h.hero]; // bei Cashout zählt, was wirklich ankam
  return paid > 0 ? (h.rake + h.jackpot) * std::clamp((H.won + H.extra) / paid, 0.0, 1.0) / h.bb : 0;
}

void basicFacts(const Hand &h, HandReview &r) {
  if (h.hero < 0) return;
  const int me = h.hero, n = int(h.players.size());
  const HPlayer &H = h.players[me];
  r.net = H.net() / h.bb; r.evNet = r.net;
  int raises = 0; bool mePfr = false; int lastRaiser = -1;
  bool stealSpot = false, someoneIn = false; r.lastStreet = 0;
  bool flopChecked = true; int flopFirstBet = -1; int pfAgg = -1;
  for (auto &a : h.acts) {
    if (isBlind(a.act)) continue;
    if (a.street == 0) {
      if (a.player == me) {
        if (raises == 1 && !mePfr) r.flags |= F_3BET_CHANCE;
        if (raises >= 2 && mePfr && lastRaiser != me) { r.flags |= F_FACED3; if (a.act == HAct::Fold) r.flags |= F_FOLD3; }
        if (raises == 0 && !someoneIn && (H.pos == "CO" || H.pos == "BTN" || H.pos == "SB")) { stealSpot = true; r.flags |= F_STEAL_CHANCE; }
        if (a.act == HAct::Call || a.act == HAct::Raise || a.act == HAct::Bet) r.flags |= F_VPIP;
        if (a.act == HAct::Raise || a.act == HAct::Bet) { r.flags |= F_PFR; if (raises == 1) r.flags |= F_3BET; if (stealSpot && raises == 0) r.flags |= F_STEAL; mePfr = true; }
      }
      if (a.act == HAct::Raise || a.act == HAct::Bet) { raises++; lastRaiser = a.player; pfAgg = a.player; someoneIn = true; }
      if (a.act == HAct::Call) someoneIn = true;
    } else if (a.street == 1) {
      if (a.player == me && pfAgg == me && flopChecked && flopFirstBet < 0) { r.flags |= F_CBET_CHANCE; if (a.act == HAct::Bet) r.flags |= F_CBET; }
      if (a.act == HAct::Bet) { flopChecked = false; flopFirstBet = a.player; }
    }
    if (a.player == me && a.allin) r.flags |= F_ALLIN;
  }
  const int streets = h.board.size() >= 5 ? 3 : h.board.size() == 4 ? 2 : h.board.size() == 3 ? 1 : 0;
  r.lastStreet = H.folded ? H.foldStreet : streets;
  if (r.lastStreet >= 1) r.flags |= F_FLOP;
  int left = 0; for (auto &p : h.players) if (!p.folded) left++;
  if (H.won > 0) r.flags |= F_WON;
  if (!H.folded && left > 1) { r.flags |= F_SHOWDOWN; if (H.won > 0) r.flags |= F_WON_SD; }
  // All-in vor dem River: Ergebnis durch die Equity ersetzen
  if (H.folded || left < 2 || H.cards[0] < 0) return;
  int lastAct = 0; for (auto &a : h.acts) if (!isBlind(a.act)) lastAct = std::max<int>(lastAct, a.street);
  if (lastAct >= 3) return;
  int canAct = 0;
  std::vector<int> who;
  uint64_t dead = 0;
  for (int p = 0; p < n; p++) {
    const HPlayer &q = h.players[p];
    if (q.cards[0] >= 0) dead |= cardBit(q.cards[0]) | cardBit(q.cards[1]);
    if (q.folded) continue;
    if (q.cards[0] < 0) return; // Karten nicht gezeigt
    if (q.stack - q.put > 0.005 * h.bb) canAct++;
    who.push_back(p);
  }
  if (canAct > 1 || h.pot <= 0) return;
  std::vector<int> b(h.board.begin(), h.board.begin() + std::min<size_t>(h.board.size(), lastAct == 0 ? 0 : size_t(lastAct) + 2));
  const uint64_t bm = maskOf(b.data(), int(b.size()));
  dead |= bm;
  // Gewinn je Pot-Schicht
  std::vector<double> lv; for (int p : who) lv.push_back(h.players[p].put);
  std::sort(lv.begin(), lv.end()); lv.erase(std::unique(lv.begin(), lv.end(), [](double x, double y) { return y - x < 1e-6; }), lv.end());
  double paid = 0; for (auto &p : h.players) paid += p.put;
  double got = 0; for (auto &p : h.players) got += p.won;
  const double keep = paid > 0 ? std::min(1.0, got / paid) : 1;
  std::vector<double> amount; std::vector<uint32_t> elig; double prev = 0;
  for (double l : lv) { double a = 0; uint32_t e = 0; for (auto &p : h.players) a += std::max(0.0, std::min(p.put, l) - prev); for (size_t k = 0; k < who.size(); k++) if (h.players[who[k]].put >= l - 1e-6) e |= 1u << k; amount.push_back(a); elig.push_back(e); prev = l; }
  size_t meAt = size_t(std::find(who.begin(), who.end(), me) - who.begin());
  double win = 0; uint64_t cnt = 0;
  auto eval = [&](uint64_t board) {
    uint32_t v[10];
    for (size_t k = 0; k < who.size(); k++) v[k] = evalMask(board | cardBit(h.players[who[k]].cards[0]) | cardBit(h.players[who[k]].cards[1]));
    for (size_t l = 0; l < amount.size(); l++) {
      if (!(elig[l] >> meAt & 1)) continue;
      int same = 0; bool best = true;
      for (size_t k = 0; k < who.size(); k++) if (elig[l] >> k & 1) { if (v[k] > v[meAt]) best = false; if (v[k] == v[meAt]) same++; }
      if (best) win += amount[l] / same;
    }
    cnt++;
  };
  const int need = 5 - int(b.size());
  std::vector<int> deck; for (int c = 0; c < 52; c++) if (!(dead & cardBit(c))) deck.push_back(c);
  if (need == 1) for (int c : deck) eval(bm | cardBit(c));
  else if (need == 2) for (size_t i = 0; i < deck.size(); i++) for (size_t j = i + 1; j < deck.size(); j++) eval(bm | cardBit(deck[i]) | cardBit(deck[j]));
  else {
    Rng g(uint64_t(h.time) * 31 + 7);
    for (int t = 0; t < 60000; t++) { uint64_t m = bm; int k = 0; while (k < need) { uint64_t c = cardBit(deck[g.below(uint32_t(deck.size()))]); if (m & c) continue; m |= c; k++; } eval(m); }
  }
  if (cnt) r.evNet = (win / double(cnt) * keep - H.put) / h.bb;
}

void trimRange(Range &r, int keep) {
  float m = 0; double sum = 0;
  for (float x : r.w) m = std::max(m, x);
  if (m <= 0) return;
  std::vector<float> v; for (float &x : r.w) { x /= m; if (x > 0) { v.push_back(x); sum += x; } }
  std::sort(v.begin(), v.end());
  double cut = 0, gone = 0; for (float x : v) { gone += x; if (gone > 0.025 * sum || x > 0.08f) break; cut = x; }
  for (int i = 0; i < NCOMBO; i++) if (r.w[i] <= cut && i != keep) r.w[i] = 0;
}

// Startklassen nach Stärke von..bis Prozent, für Linien außerhalb der Preflop-Lösung
static void bandRange(std::array<float, NCLASS> &c, double from, double to) {
  double pos = 0;
  for (uint8_t k : strengthOrder()) { double a = pos, b = pos += 100.0 * COMBO.clsCount[k] / NCOMBO; double in = std::max(0.0, std::min(b, to) - std::max(a, from)) / (b - a); c[k] *= float(std::max(0.03, in)); }
}

// Eine Hand in einer Preflop-Lösung nachgehen: Knoten und Ranges vor der Aktion `upto`
struct Track { int node = 0; std::vector<ClassRange> cls; };
static Track track(const Hand &h, const Preflop &P, size_t upto) {
  Track T; ClassRange one; one.fill(1.f); T.cls.assign(h.players.size(), one);
  int raises = 0;
  for (size_t i = 0; i < upto && i < h.acts.size() && h.acts[i].street == 0; i++) {
    const HAction &a = h.acts[i]; const int p = a.player;
    if (isBlind(a.act)) { if (a.act == HAct::Straddle || a.act == HAct::DeadBlind) T.node = -1; continue; }
    // Sitzt im Baum der gleiche Spieler an der Reihe?
    if (T.node >= 0 && (P.t[T.node].kind != PfKind::Act || P.t[T.node].player != h.players[p].order)) T.node = -1;
    const Act act = toAct(a, h.bb);
    const int ch = T.node >= 0 ? P.child(T.node, act) : -1;
    if (ch >= 0) { float w[NCLASS]; P.played(T.node, ch - P.t[T.node].first, w); for (int k = 0; k < NCLASS; k++) T.cls[p][k] *= w[k]; }
    else if (act.kind == ActKind::Call) bandRange(T.cls[p], raises ? 3 : 12, raises == 0 ? 60 : raises == 1 ? 28 : raises == 2 ? 11 : 6);
    else if (act.kind == ActKind::Raise) bandRange(T.cls[p], 0, raises == 0 ? 22 : raises == 1 ? 9 : 3.5);
    T.node = ch;
    if (act.kind == ActKind::Raise) raises++;
  }
  if (T.node >= 0 && upto < h.acts.size() && (P.t[T.node].kind != PfKind::Act || P.t[T.node].player != h.players[h.acts[upto].player].order)) T.node = -1;
  return T;
}

// Anteil am Pot, wenn alle Karten kommen: eigene Hand gegen Startklassen-Ranges,
// auch mit Nebenpots. layer: Betrag und Gegner, die darum mitspielen (Bits).
struct PotLayer { double amount; uint32_t who; };
static double showdownShare(int combo, const std::vector<ClassRange> &opp, const std::vector<PotLayer> &layers, uint64_t seed, int runs = 24000) {
  const int n = int(opp.size());
  const uint64_t mine = cardBit(COMBO.c1[combo]) | cardBit(COMBO.c2[combo]);
  std::vector<std::vector<float>> cum(n); std::vector<std::vector<int>> hand(n);
  for (int j = 0; j < n; j++) { float s = 0; for (int i = 0; i < NCOMBO; i++) { const uint64_t m = cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i]); const float w = opp[j][COMBO.cls[i]]; if ((m & mine) || w < 1e-4f) continue; s += w; cum[j].push_back(s); hand[j].push_back(i); } if (s <= 0) return -1; }
  Rng g(seed); double win = 0, all = 0; int ok = 0;
  for (auto &l : layers) all += l.amount;
  if (n == 1) { // ein Gegner: genau aus der Tabelle, was über seinen Stack hinausgeht, kommt zurück
    const int a = COMBO.cls[combo]; double m = 0, e = 0;
    for (int b = 0; b < NCLASS; b++) { const double w = double(opp[0][b]) * classPairs(a, b); m += w; e += w * classEquity(a, b); }
    if (m <= 0) return -1;
    for (auto &l : layers) win += l.amount * (l.who ? e / m : 1.0);
    return win / all;
  }
  for (int t = 0; t < 60000 && ok < runs; t++) {
    uint64_t used = mine; int c[PF_MAXP]; bool clash = false;
    for (int j = 0; j < n && !clash; j++) {
      const float u = float(g.unit()) * cum[j].back(); c[j] = hand[j][std::min(hand[j].size() - 1, size_t(std::upper_bound(cum[j].begin(), cum[j].end(), u) - cum[j].begin()))];
      const uint64_t m = cardBit(COMBO.c1[c[j]]) | cardBit(COMBO.c2[c[j]]); clash = m & used; used |= m;
    }
    if (clash) continue;
    uint64_t b = 0; for (int k = 0; k < 5;) { const uint64_t x = cardBit(int(g.below(52))); if ((used | b) & x) continue; b |= x; k++; }
    const uint32_t me = evalMask(b | mine); uint32_t v[PF_MAXP]; for (int j = 0; j < n; j++) v[j] = evalMask(b | cardBit(COMBO.c1[c[j]]) | cardBit(COMBO.c2[c[j]]));
    for (auto &l : layers) { int same = 1; bool best = true; for (int j = 0; j < n; j++) if (l.who >> j & 1) { if (v[j] > me) best = false; else if (v[j] == me) same++; } if (best) win += l.amount / same; }
    ok++;
  }
  return ok > 100 && all > 0 ? win / ok / all : -1;
}

void judge(Decision &d) {
  // Maßstab ist der beste Zug, den die Lösung auch wirklich spielt. Ein Zug mit höherem EV,
  // aber ohne Anteil, ist Rechenrauschen: sonst würde er gespielt.
  float best = -1e9f; d.bestAt = -1;
  for (int round = 0; round < 2 && d.bestAt < 0; round++)
    for (size_t i = 0; i < d.options.size(); i++) if ((round || d.options[i].freq >= 0.05f) && d.options[i].ev > best) { best = d.options[i].ev; d.bestAt = int(i); }
  if (d.playedAt < 0 || d.bestAt < 0) { d.verdict = UNKNOWN; return; }
  const Option &p = d.options[size_t(d.playedAt)], &q = d.options[size_t(d.bestAt)];
  d.loss = std::max(0.f, best - p.ev);
  auto agg = [](const Option &o) { return o.act.kind == ActKind::Bet || o.act.kind == ActKind::Raise; };
  const float base = d.accuracy > 0 ? d.accuracy : errorLimit(d.street, d.pot) * (d.street && d.players > 2 ? 1.5f : 1.f);
  d.limit = base * (agg(p) && agg(q) ? 2.f : 1.f); // nur die Größe daneben: das wiegt weniger
  if (d.loss > d.limit && p.freq < 0.1f) d.verdict = WRONG;
  else if (d.loss > 0.4f * d.limit && p.freq < 0.25f) d.verdict = CLOSE;
  else d.verdict = RIGHT;
  if (d.verdict != WRONG && p.freq >= 0.25f) d.loss = std::min(d.loss, d.limit);
}

const char *potTypeName(int raises) { return raises == 0 ? "Limp-Pot" : raises == 1 ? "Raise-Pot" : raises == 2 ? "3-Bet-Pot" : "4-Bet-Pot"; }

void preflopSpot(Decision &d, const std::string &pos, int raises, int callers, int limpers, const std::string &rp, bool opened) {
  if (raises == 0) { d.group = limpers ? "Preflop gegen Limp" : "Preflop eröffnen"; d.spot = limpers ? pos + " gegen " + (limpers > 1 ? "mehrere Limps" : "Limp") : pos + " eröffnen"; }
  else if (raises == 1) { d.group = callers ? "Preflop gegen Raise und Call" : "Preflop gegen Raise"; d.spot = pos + " gegen " + rp + "-Raise" + (callers ? " und Call" : ""); }
  else if (raises == 2) { d.group = opened ? "Preflop gegen 3-Bet" : "Preflop kalt gegen 3-Bet"; d.spot = pos + " gegen " + rp + "-3-Bet"; }
  else { d.group = "Preflop gegen 4-Bet"; d.spot = pos + " gegen " + rp + (raises == 3 ? "-4-Bet" : "-All-in"); }
  if (raises) d.villain = rp;
}

QuickConfig streetConfig(const std::vector<int> &board, std::vector<Range> ranges, std::vector<float> rem, float pot, int hero, float rake, float rakeCap, const ReviewEffort &e) {
  QuickConfig q;
  const int np = int(ranges.size()), st = int(board.size()) - 2;
  q.board = board; q.range = std::move(ranges); q.rem = std::move(rem); q.pot = pot; q.hero = hero; q.rake = rake; q.rakeCap = rakeCap;
  q.heroBets = np == 2 ? std::vector<float>{0.33f, 0.75f, 1.25f} : np == 3 ? std::vector<float>{0.4f, 0.85f} : std::vector<float>{0.6f};
  q.villainBets = {0.66f};
  q.sideRaises = np == 2;
  q.riversPerTurn = np == 2 ? e.rivers : std::max(3, e.rivers / 2);
  q.hsLevels = e.strength; q.riverK = e.river; q.exact = e.exact; q.evalRuns = e.evalRuns;
  const double part = st == 3 ? 0.5 : np == 2 ? 1 : np == 3 ? 0.4 : 0.25;
  q.batch = st == 3 ? 1 : 4;
  q.iterations = std::max(st == 3 ? 400 : 60, int(e.runs * part) / q.batch);
  return q;
}

// Entscheidung an einem Knoten: alle Möglichkeiten mit EV, dazu die Beschreibung der Lage
Decision quickDecision(const Quick &Q, int nd, int hi, int combo, const std::string &potName, bool agg, const std::vector<std::string> &names) {
  Decision d;
  const QNode &x = Q.tree[nd]; const int np = Q.n, st = Q.street + 1;
  d.street = st;
  double top = 0, sum = 0; for (int j = 0; j < np; j++) { top = std::max(top, double(x.put[j])); sum += x.put[j]; }
  const double mine = x.put[hi], base = Q.cfg.pot;
  int bets = 0, last = -1; for (int i = nd; i > 0; i = Q.tree[i].parent) if (Q.tree[i].act.kind == ActKind::Bet || Q.tree[i].act.kind == ActKind::Raise) { if (!bets) last = Q.tree[Q.tree[i].parent].player; bets++; }
  d.pot = float(base + sum); d.toCall = float(std::max(0.0, std::min(top, double(Q.cfg.rem[hi])) - mine)); d.stack = float(Q.cfg.rem[hi] - mine); d.put = float(mine);
  int alive = 0, lastAlive = -1; for (int j = 0; j < np; j++) if (x.active >> j & 1) { alive++; lastAlive = j; }
  d.players = alive; d.ip = lastAlive == hi; d.quality = np == 2 ? 1 : 0;
  const auto &V = Q.values[nd]; const int g = Q.at[hi][combo], H = Q.H[hi];
  for (int c = 0; c < x.nAct; c++) {
    Option o; o.act = Q.tree[x.first + c].act;
    o.ev = V.ev[size_t(c) * H + g]; // Fold = 0
    o.freq = V.sigma[size_t(c) * H + g];
    d.options.push_back(o);
  }
  d.equity = float(Q.handEquity(hi, g, nd));
  const HandKind hk = classify(Q.cfg.board, COMBO.c1[combo], COMBO.c2[combo]); d.made = hk.made; d.draw = hk.draw;
  const char *str = st == 1 ? "Flop" : st == 2 ? "Turn" : "River";
  const bool facing = d.toCall > 1e-6f;
  std::string sit;
  if (!facing) sit = nd == 0 ? "als Erster" : "nach Check";
  else { const double rel = top / std::max(0.01, base + sum - top - (bets > 1 ? mine : 0)); sit = bets > 1 ? "gegen Raise" : rel < 0.45 ? "gegen kleine Bet" : rel < 0.9 ? "gegen mittlere Bet" : "gegen große Bet"; }
  d.group = std::string(str) + (!facing ? (agg ? " als Angreifer" : " als Verteidiger") : bets > 1 ? " gegen Raise" : " gegen Bet");
  d.spot = std::string(str) + ", " + potName + (alive > 2 ? " mehrere Spieler" : "") + ", " + (d.ip ? "in Position" : "ohne Position") + ", " + sit;
  if (last < 0 || last == hi) { last = -1; for (int j = 0; j < np && last < 0; j++) if (j != hi && (x.active >> j & 1)) last = j; }
  if (last >= 0) d.villain = names[last];
  return d;
}

// Ranges nach einer Straße: Ausgangsrange mal gespielte Züge. Seltene Züge haben in der Lösung
// schon eine sinnvolle Range, weil dort jeder ab und zu danebengreift (QuickConfig::tremble).
std::vector<Range> rangesAfter(Quick &Q, const std::vector<int> &nodes, int end, int) {
  const int np = Q.n; const float mix = 0.03f; // ganz fällt keine Hand weg
  std::vector<Range> out(np);
  std::vector<std::vector<float>> w(np); for (int j = 0; j < np; j++) w[j].assign(Q.M[j], 1.f);
  for (size_t k = 0; k < nodes.size(); k++) {
    const QNode &x = Q.tree[nodes[k]]; const int j = x.player, H = Q.H[j], c = (k + 1 < nodes.size() ? nodes[k + 1] : end) - x.first;
    if (!(Q.tree[end].active >> j & 1)) continue;
    const std::vector<float> &sg = Q.strategyAt(nodes[k]); const auto re = Q.reachAt(j, nodes[k]);
    double s = 0, m = 0; for (int g = 0; g < Q.M[j]; g++) { s += re[g] * sg[size_t(c) * H + g]; m += re[g]; }
    const float f = m > 0 ? float(s / m) : 1.f;
    for (int g = 0; g < Q.M[j]; g++) w[j][g] *= (1 - mix) * sg[size_t(c) * H + g] + mix * f;
  }
  for (int j = 0; j < np; j++) for (int g = 0; g < Q.M[j]; g++) out[j].w[Q.combo[j][g]] = Q.cfg.range[j].w[Q.combo[j][g]] * w[j][g];
  return out;
}

// Ein Knoten der Preflop-Lösung mit den echten Beträgen der Hand. Die Lösung kennt nur
// feste Einsatzgrößen; weicht die Hand davon ab, werden die EVs umgerechnet.
class RealNode {
public:
  RealNode(const Preflop &P, int node, const Act &act, float pot, float toCall, float top) : P_(P), node_(node), child_(P.child(node, act)), act_(act), pot_(pot), toCall_(toCall), top_(top) {
    const PfNode &x = P.t[node]; float t = 0;
    for (int j = 0; j < P.cfg.n; j++) { t = std::max(t, P.bet(x, j)); potT_ += x.put[j]; }
    callT_ = t - P.bet(x, x.player); scale_ = x.raises ? std::clamp(top / std::max(0.01f, t), 0.4f, 2.5f) : 1.f;
    moved_ = std::fabs(scale_ - 1) > 0.02f || std::fabs(pot - potT_) > 0.05f * potT_;
  }
  int played() const { return child_ - P_.t[node_].first; }
  std::vector<Option> at(int cls) const {
    const PfNode &x = P_.t[node_]; std::vector<Option> v;
    for (int k = 0; k < x.nAct; k++) {
      Option o; o.act = P_.t[x.first + k].act; o.ev = P_.ev(node_, k, cls) + x.put[x.player]; o.freq = P_.freq(node_, k, cls);
      if (moved_ && o.act.kind == ActKind::Call) { const float share = (o.ev + callT_) / (potT_ + callT_); o.ev = share * (pot_ + toCall_) - toCall_; }
      if (moved_ && (o.act.kind == ActKind::Check || o.act.kind == ActKind::Raise)) o.ev *= pot_ / std::max(0.01f, potT_); // ein Bluff mit EV 0 bleibt bei 0
      if (o.act.kind == ActKind::Raise && !o.act.allin) o.act.to *= scale_;
      if (o.act.kind == ActKind::Call) o.act.to = top_;
      o.played = k == played();
      if (o.played && act_.kind == ActKind::Raise) { o.act.to = act_.to; o.act.allin = act_.allin; }
      v.push_back(o);
    }
    if (std::fabs(scale_ - 1) > 0.15f) { // andere Preise, andere Häufigkeiten
      float best = -1e9f, sum = 0; for (auto &o : v) best = std::max(best, o.ev);
      for (auto &o : v) sum += o.freq = std::exp((o.ev - best) / 0.08f);
      for (auto &o : v) o.freq /= sum;
    }
    return v;
  }

private:
  const Preflop &P_; int node_, child_; Act act_;
  float pot_, toCall_, top_, potT_ = 0, callT_ = 0, scale_ = 1; bool moved_ = false;
};

HandReview reviewHand(const Hand &h, PreflopBook &book, Pool &pool, const ReviewSettings &set, const ReviewEffort &eff, const ReviewHook *hook) {
  HandReview R;
  basicFacts(h, R);
  if (h.hero < 0 || h.players[h.hero].cards[0] < 0) { R.note = "Eigene Karten fehlen"; return R; }
  if (!usable(h)) { R.note = "Tischgröße nicht unterstützt"; return R; }
  const int n = int(h.players.size()), me = h.hero;
  const double bb = h.bb;
  const float rake = h.tournament ? 0 : set.rake;
  const int myCombo = comboIndex(h.players[me].cards[0], h.players[me].cards[1]), myCls = COMBO.cls[myCombo];
  const auto depths = depthsFor(h);
  std::vector<double> put(n, 0.0), live(n, 0.0);
  std::vector<bool> folded(n, false);

  // ---- vor dem Flop ----
  int raises = 0, callers = 0, limpers = 0, lastRaiser = -1, opener = -1;
  size_t i = 0;
  for (; i < h.acts.size(); i++) {
    const HAction &a = h.acts[i];
    if (a.street > 0) break;
    const int p = a.player;
    if (isBlind(a.act)) { put[p] += a.add; live[p] = a.to; continue; }
    const HPlayer &pl = h.players[p];
    const Act act = toAct(a, bb);
    if (p == me) {
      double pot = 0, top = 0; for (int j = 0; j < n; j++) { pot += put[j]; top = std::max(top, live[j]); }
      const double left = pl.stack - put[me], pay = std::min(top - live[me], left);
      Decision d; d.index = int(i); d.street = 0; d.pot = float(pot / bb); d.toCall = float(pay / bb); d.stack = float(left / bb);
      for (int j = 0; j < n; j++) d.players += !folded[j];
      d.players -= 2;
      d.put = float(live[me] / bb);
      preflopSpot(d, pl.pos, raises, callers, limpers, lastRaiser >= 0 ? h.players[lastRaiser].pos : "", opener == me);
      float depth = 100; for (auto &x : depths) if (x.index == int(i)) depth = x.bb;
      const auto sol = book.get(configFor(h, set, depth), pool); const Preflop &P = *sol;
      const Track T = track(h, P, i);
      std::function<std::vector<Option>(int cls, int combo)> options; // für jede Startklasse
      // Ist nach einem Call alles entschieden? Dann zählen nur Equity und echte Beträge.
      bool last = raises > 0 && pay > 1e-9;
      for (int j = 0; j < n && last; j++) if (j != me && !folded[j]) { const bool in = h.players[j].stack - put[j] < 0.005 * bb, matched = live[j] >= top - 1e-9; last = in || (matched && pay >= left - 0.005 * bb); }
      if (last) {
        std::vector<double> paid(put); paid[me] += pay;
        std::vector<ClassRange> opp; std::vector<int> who; for (int j = 0; j < n; j++) if (j != me && !folded[j]) { who.push_back(j); opp.push_back(T.cls[j]); }
        std::vector<double> lv{paid[me]}; for (int j : who) if (paid[j] < paid[me] - 1e-9) lv.push_back(paid[j]);
        std::sort(lv.begin(), lv.end()); lv.erase(std::unique(lv.begin(), lv.end(), [](double x, double y) { return y - x < 1e-9; }), lv.end());
        std::vector<PotLayer> layers; double prev = 0, all = 0;
        for (double l : lv) { PotLayer L{0, 0}; for (int j = 0; j < n; j++) L.amount += std::max(0.0, std::min(paid[j], l) - prev); for (size_t k = 0; k < who.size(); k++) if (paid[who[k]] >= l - 1e-9) L.who |= 1u << k; L.amount /= bb; all += L.amount; layers.push_back(L); prev = l; }
        double cut = all * rake; if (set.rakeCap > 0 && !h.tournament) cut = std::min(cut, double(set.rakeCap));
        if (!h.tournament && set.drop > 0 && all >= set.dropFrom) cut += set.drop;
        d.accuracy = float(std::max(0.2, (T.node >= 0 ? 0.025 : 0.04) * all));
        options = [=, lim = d.accuracy, seed = uint64_t(h.time) * 131 + i](int, int combo) {
          Option f, c; f.act.kind = ActKind::Fold; f.act.to = float(live[me] / bb); c.act.kind = ActKind::Call; c.act.to = float((live[me] + pay) / bb); c.act.allin = pay >= left - 0.005 * bb;
          const double share = showdownShare(combo, opp, layers, seed, combo == myCombo ? 24000 : 3000);
          c.ev = share < 0 ? 0.f : float(share * (all - cut) - pay / bb);
          c.freq = std::clamp(0.5f + 0.5f * c.ev / lim, 0.f, 1.f); f.freq = 1 - c.freq;
          (act.kind == ActKind::Fold ? f : c).played = true;
          return std::vector<Option>{f, c};
        };
        d.playedAt = act.kind == ActKind::Fold ? 0 : 1;
      } else if (T.node >= 0 && P.child(T.node, act) >= 0) {
        auto real = std::make_shared<RealNode>(P, T.node, act, d.pot, d.toCall, float(top / bb));
        options = [real](int cls, int) { return real->at(cls); };
        d.playedAt = real->played(); d.accuracy = std::max(errorLimit(0, d.pot), 0.035f * (d.pot + d.toCall));
      }
      if (options) { d.options = options(myCls, myCombo); judge(d); if (last && d.options[1].ev > -pay / bb) d.equity = float((d.options[1].ev + pay / bb) / std::max(1e-9, d.pot + pay / bb)); }
      else if (R.note.empty()) R.note = "Vor dem Flop nicht ganz bewertet (zu seltene Linie)";
      if (hook && hook->pre && options) {
        PreView v; v.hero = T.cls[me];
        for (int j = 0; j < n; j++) if (j != me && !folded[j]) v.others.push_back({h.players[j].pos, T.cls[j]});
        v.freq.resize(d.options.size()); v.ev.resize(d.options.size()); for (auto &o : d.options) v.actions.push_back(o.act);
        for (int c = 0, k = 0; k < NCLASS; k++) {
          while (COMBO.cls[c] != k) c = (c + 1) % NCOMBO;
          const auto o = k == myCls ? d.options : options(k, c);
          for (size_t a = 0; a < o.size(); a++) { v.freq[a][k] = o[a].freq; v.ev[a][k] = o[a].ev; }
        }
        hook->pre(d, v);
      }
      R.decisions.push_back(std::move(d));
    }
    put[p] += a.add; live[p] = a.to;
    if (a.act == HAct::Fold) folded[p] = true;
    if (a.act == HAct::Raise || a.act == HAct::Bet) { raises++; if (raises == 1) opener = p; lastRaiser = p; callers = 0; }
    if (a.act == HAct::Call) { if (raises == 0) limpers++; else callers++; }
  }

  // ---- nach dem Flop ----
  if (h.board.size() >= 3 && !folded[me] && !depths.empty() && depths.back().index < 0) {
    const auto sol = book.get(configFor(h, set, depths.back().bb), pool);
    const Track T = track(h, *sol, i);
    const std::string potName = potTypeName(raises);
    auto post = [&](int p) { return n == 2 ? 1 - h.players[p].order : (h.players[p].order + 2) % n; };
    // Rechnet alle Straßen durch. pass: jede Rechnung nimmt andere Zufallszahlen
    auto play = [&](int pass) {
      std::vector<Decision> made; std::vector<double> paid(put); std::vector<bool> out(folded); int raiser = lastRaiser;
      std::vector<Range> range(n); for (int p = 0; p < n; p++) range[p] = Range::fromClasses(T.cls[p].data());
      size_t at = i;
      for (int st = 1; st <= 3 && !out[me]; st++) {
        if (int(h.board.size()) < st + 2) break;
        std::vector<int> act;
        for (int p = 0; p < n; p++) if (!out[p]) act.push_back(p);
        std::sort(act.begin(), act.end(), [&](int a, int b) { return post(a) < post(b); });
        if (act.size() < 2) break;
        size_t e = at; bool heroActs = false, later = false;
        while (e < h.acts.size() && h.acts[e].street == st) { heroActs |= h.acts[e].player == me; e++; }
        for (size_t k = e; k < h.acts.size(); k++) later |= h.acts[k].player == me;
        if (!heroActs && !later) break;
        if (act.size() > size_t(QMAXP)) { R.note = "Mehr als sechs Spieler am Flop"; break; }
        const std::vector<int> board(h.board.begin(), h.board.begin() + st + 2);
        double pot = 0; for (double x : paid) pot += x;
        const int np = int(act.size()); int hi = 0;
        std::vector<Range> rs; std::vector<float> rem; std::vector<std::string> names;
        for (int k = 0; k < np; k++) {
          const int p = act[k];
          Range r = range[p];
          r.removeCards(board);
          if (r.empty()) { r = Range::full(); r.removeCards(board); }
          trimRange(r, p == me ? myCombo : -1);
          if (p == me) { hi = k; r.w[myCombo] = std::max(r.w[myCombo], 0.02f); }
          rs.push_back(r); rem.push_back(float((h.players[p].stack - paid[p]) / bb)); names.push_back(h.players[p].pos);
        }
        QuickConfig q = streetConfig(board, std::move(rs), std::move(rem), float(pot / bb), hi, rake, set.rakeCap, eff);
        q.seed = (uint64_t(h.time) + uint64_t(st)) ^ ((uint64_t(pass) + 16 * eff.salt) * 0x9E3779B97F4A7C15ull);
        for (size_t k = at; k < e; k++) {
          Act a = toAct(h.acts[k], bb);
          q.path.push_back(a);
          q.pathPlayer.push_back(int(std::find(act.begin(), act.end(), int(h.acts[k].player)) - act.begin()));
        }
        // Entscheidungen auf dem gespielten Weg
        int nd = 0; bool lost = false; std::vector<int> way;
        std::unique_ptr<Quick> quick;
        auto walk = [&](const QuickConfig &cfg, std::vector<Decision> &ds) {
          quick.reset(); quick = std::make_unique<Quick>(cfg);
          Quick &Q = *quick; Q.solve();
          if (hook && hook->post) Q.evaluate(hi); else Q.evaluateHand(hi, Q.at[hi][size_t(myCombo)]);
          nd = 0; lost = false; way.clear(); ds.clear();
          for (size_t k = at; k < e; k++) {
            const HAction &a = h.acts[k];
            if (Q.tree[nd].kind != QKind::Action || Q.tree[nd].player != q.pathPlayer[k - at]) { lost = true; return; }
            int nx = -1;
            for (int c = 0; c < Q.tree[nd].nAct; c++) if (Q.tree[Q.tree[nd].first + c].onPath) nx = Q.tree[nd].first + c;
            if (nx < 0) { lost = true; return; }
            if (a.player == me) {
              Decision d = quickDecision(Q, nd, hi, myCombo, potName, raiser == me, names);
              d.index = int(k); d.playedAt = nx - Q.tree[nd].first; d.options[size_t(d.playedAt)].played = true;
              judge(d);
              ds.push_back(std::move(d));
            }
            way.push_back(nd); nd = nx;
          }
        };
        std::vector<Decision> ds;
        walk(q, ds);
        Quick &Q = *quick;
        for (auto &d : ds) {
          d.pass = pass;
          if (hook && hook->post) hook->post(d, Q, way[size_t(d.index) - at], hi, names);
          made.push_back(std::move(d));
        }
        if (later && !lost) { auto rn = rangesAfter(Q, way, nd, hi); for (int j = 0; j < np; j++) range[act[j]] = rn[j]; }
        for (size_t k = at; k < e; k++) { paid[h.acts[k].player] += h.acts[k].add; if (h.acts[k].act == HAct::Fold) out[h.acts[k].player] = true; if (h.acts[k].act == HAct::Bet || h.acts[k].act == HAct::Raise) raiser = h.acts[k].player; }
        at = e;
        if (lost) { if (R.note.empty()) R.note = "Ab hier nicht bewertet (ungewöhnlicher Ablauf)"; break; }
      }
      return made;
    };
    // Jede Rechnung schwankt etwas, und die Ranges hängen an den Straßen davor. Sieht ein Zug nach
    // einem Fehler aus, wird die Hand neu gerechnet, bis sich zwei einig sind. Sonst entscheidet
    // die Mehrheit. Gezeigt wird die Rechnung mit dem mittleren Verlust.
    auto isWrong = [](const Decision &d) { return d.verdict == WRONG; };
    std::vector<std::vector<Decision>> run{play(0)};
    if (std::any_of(run[0].begin(), run[0].end(), isWrong)) while (int(run.size()) < eff.opinions) {
      run.push_back(play(int(run.size())));
      bool same = run.back().size() == run[0].size(); for (size_t k = 0; same && k < run[0].size(); k++) same = isWrong(run[0][k]) == isWrong(run.back()[k]);
      if (run.size() == 2 && same) break;
    }
    std::vector<Decision> ds;
    for (size_t k = 0; k < run[0].size(); k++) {
      std::vector<Decision *> v; for (auto &r : run) if (k < r.size() && r[k].index == run[0][k].index) v.push_back(&r[k]);
      std::stable_sort(v.begin(), v.end(), [](auto *a, auto *b) { return a->loss < b->loss; });
      Decision &d = *v[(v.size() - 1) / 2]; if (run.size() > 1 && d.quality == 1) d.quality = 2;
      ds.push_back(std::move(d));
    }
    for (auto &d : ds) R.decisions.push_back(std::move(d));
  }
  for (auto &d : R.decisions) if (d.verdict == WRONG) { R.loss += d.loss; R.worst = std::max(R.worst, double(d.loss)); }
  return R;
}

} // namespace ps
