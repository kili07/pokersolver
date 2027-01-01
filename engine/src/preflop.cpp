#include "preflop.hpp"
#include "equity.hpp"
#include "kernels.hpp"
#include "platform.hpp"
#include "preflop_model.hpp"
#include "hh.hpp"

namespace ps {

static constexpr float EPS = 1e-3f;
static constexpr int HP = 176; // 169 aufgefüllt auf ein Vielfaches von 8

std::vector<double> icmValues(const std::vector<double> &st, const std::vector<double> &pay) {
  const int n = int(st.size()), places = std::min<int>(n, int(pay.size()));
  std::vector<double> out(n, 0.0);
  double total = 0; for (double x : st) total += x;
  if (total <= 0 || n > 16) return out;
  // P[Menge] = Wahrscheinlichkeit, dass genau diese Spieler die ersten Plätze belegen
  std::vector<double> P(size_t(1) << n, 0.0), S(size_t(1) << n, 0.0);
  P[0] = 1;
  for (uint32_t m = 0; m < (1u << n); m++) {
    if (m) { int b = __builtin_ctz(m); S[m] = S[m & (m - 1)] + st[b]; }
    int k = popcount(m);
    if (P[m] <= 0 || k >= places) continue;
    double left = total - S[m];
    for (int i = 0; i < n; i++) {
      if (m >> i & 1) continue;
      double p = left > 1e-12 ? P[m] * st[i] / left : P[m] / (n - k);
      out[i] += p * pay[k];
      P[m | (1u << i)] += p;
    }
  }
  return out;
}

std::string PfConfig::key() const {
  std::string s = "v6m" + std::to_string(modelId());
  auto add = [&](const char *k, double v) { char b[48]; std::snprintf(b, sizeof b, "_%s%g", k, v); s += b; };
  add("n", n);
  bool same = true; for (float x : stack) same &= std::fabs(x - stack[0]) < 1e-4f;
  if (same) add("s", stack.empty() ? 0 : stack[0]); else for (float x : stack) add("s", x);
  add("sb", sb); add("a", ante); add("ba", bbAnte); add("r", rake); add("rc", rakeCap); add("d", drop); add("df", dropFrom);
  add("o", open); add("os", openSb); add("ob", openBtn); add("i", iso); add("ip", isoPer); add("ti", threeIp); add("to", threeOop); add("pc", perCaller);
  add("fi", fourIp); add("fo", fourOop); add("j", jamBelow); add("l", limpAll); add("pf", pushFold); add("mf", maxFlop); add("ml", maxLimp); add("it", iterations); add("t", tremble);
  for (double p : payouts) add("p", p);
  for (float o : others) add("x", o);
  return s;
}

Preflop::Preflop(const PfConfig &c) : cfg(c) {
  if (cfg.n < 2 || cfg.n > PF_MAXP) throw std::runtime_error("Preflop: 2 bis 9 Spieler");
  if (cfg.stack.size() == 1) { const float all = cfg.stack[0]; cfg.stack.assign(cfg.n, all); } // erst kopieren: assign darf nicht auf sich selbst zeigen
  if (int(cfg.stack.size()) != cfg.n) throw std::runtime_error("Preflop: Stacks fehlen");
  icm_ = !cfg.payouts.empty();
  build();
  buildLeaves();
}

std::string Preflop::pos(int i) const {
  const int n = cfg.n;
  if (n == 2) return i == 0 ? "BTN" : "BB";
  return posName((i + 3) % n, n);
}
int Preflop::posIndex(const std::string &p) const {
  for (int i = 0; i < cfg.n; i++) if (pos(i) == p) return i;
  return -1;
}

void Preflop::build() {
  const int n = cfg.n;
  const int sbP = n == 2 ? 0 : n - 2, bbP = n - 1, btn = n == 2 ? 0 : n - 3;
  t.clear();
  PfNode r;
  for (int i = 0; i < n; i++) r.put[i] = std::min(cfg.ante, cfg.stack[i]);
  auto live = [&](const PfNode &x, int i) { return bet(x, i); };
  r.put[sbP] = std::min(cfg.stack[sbP], r.put[sbP] + cfg.sb);
  r.put[bbP] = std::min(cfg.stack[bbP], dead(bbP) + 1);
  for (int i = 0; i < n; i++) if (cfg.stack[i] - r.put[i] < EPS) r.allin |= uint16_t(1 << i);
  t.push_back(r);
  struct St { int limpers = 0, callers = 0; float lastTo = 1, lastInc = 1; int aggressor = -1; uint16_t pending = 0, inPot = 0; };
  std::function<void(int, int, St)> grow = [&](int ni, int p, St s) {
    if (t.size() > 400000) throw std::runtime_error("Preflop-Baum zu groß, bitte weniger Optionen");
    const PfNode x = t[ni];
    const float base = x.put[p] - live(x, p);          // Ante
    const float mine = live(x, p), maxTo = s.lastTo, all = cfg.stack[p] - base;
    const float toCall = std::max(0.f, maxTo - mine);
    float cover = 0; // größter Betrag, den ein anderer noch mitgehen kann
    for (int j = 0; j < n; j++) if (j != p && !(x.folded >> j & 1)) { cover = std::max(cover, cfg.stack[j] - (x.put[j] - live(x, j))); }
    const float cap = std::min(all, cover);
    std::vector<Act> A;
    const bool inBefore = s.inPot >> p & 1;
    if (toCall <= EPS) A.push_back({ActKind::Check, false, mine});
    else A.push_back({ActKind::Fold, false, mine});
    // Wie viele wären nach einem Call dabei?
    int inPot = popcount(uint32_t(s.inPot & ~x.folded & ~(1 << p)));
    const bool facingAllin = maxTo >= cap - EPS;
    if (toCall > EPS) {
      bool ok = false;
      if (cfg.pushFold) ok = x.raises > 0;
      else if (x.raises == 0) ok = (cfg.limpAll || p == sbP) && s.limpers < cfg.maxLimp;
      else if (x.raises == 1) ok = inPot < cfg.maxFlop && (p == bbP || s.callers < 2 || inBefore);
      else if (x.raises == 2) ok = inPot < cfg.maxFlop && (inBefore || s.callers == 0);
      else ok = inBefore || facingAllin;
      if (facingAllin) ok = inPot < std::max(3, cfg.maxFlop);
      if (ok) { float to = std::min(maxTo, all); A.push_back({ActKind::Call, to >= all - EPS, to}); }
    }
    // Raises
    if (cap > maxTo + EPS && toCall < all - EPS) {
      auto add = [&](float to) {
        to = std::max(to, maxTo + s.lastInc);
        if (to >= 0.42f * cap || to >= cap - EPS) to = cap;
        for (auto &a : A) if (a.kind == ActKind::Raise && std::fabs(a.to - to) < 0.05f) return;
        A.push_back({ActKind::Raise, to >= cap - EPS, to}); // mehr als den größten Gegnerstack kann niemand gewinnen
      };
      auto post = [&](int i) { return postOrder(i); };
      if (cfg.pushFold) { if (x.raises < 2) add(cap); }
      else if (x.raises == 0) {
        float o = p == sbP && n > 2 ? cfg.openSb : p == btn ? cfg.openBtn : cfg.open;
        if (s.limpers > 0) o = cfg.iso + cfg.isoPer * float(s.limpers) + (p == sbP || p == bbP ? 1.f : 0.f);
        add(o);
      } else if (x.raises == 1) {
        bool ip = post(p) > post(s.aggressor);
        add(s.lastTo * ((ip ? cfg.threeIp : cfg.threeOop) + cfg.perCaller * float(s.callers)));
      } else if (x.raises == 2) {
        bool ip = post(p) > post(s.aggressor);
        if (inBefore || s.callers == 0) add(s.lastTo * ((ip ? cfg.fourIp : cfg.fourOop) + 0.5f * float(s.callers)));
      } else add(cap);
      if (!cfg.pushFold && all <= cfg.jamBelow) add(cap);
    }
    const int first = int(t.size());
    t[ni].kind = PfKind::Act; t[ni].player = int8_t(p); t[ni].nAct = uint8_t(A.size()); t[ni].first = first;
    for (auto &a : A) {
      PfNode y; y.parent = ni; y.act = a; y.folded = x.folded; y.allin = x.allin; y.raises = x.raises;
      std::copy(x.put, x.put + PF_MAXP, y.put);
      if (a.kind == ActKind::Fold) y.folded |= uint16_t(1 << p);
      else y.put[p] = base + a.to;
      if (cfg.stack[p] - y.put[p] < EPS) y.allin |= uint16_t(1 << p);
      if (a.kind == ActKind::Raise) y.raises++;
      t.push_back(y);
    }
    for (size_t k = 0; k < A.size(); k++) {
      const int ci = first + int(k);
      St q = s;
      q.pending &= uint16_t(~(1 << p));
      const PfNode y = t[ci];
      if (A[k].kind == ActKind::Raise) {
        q.pending = 0;
        for (int j = 0; j < n; j++) if (j != p && !(y.folded >> j & 1) && !(y.allin >> j & 1)) q.pending |= uint16_t(1 << j);
        q.lastInc = A[k].to - maxTo; q.lastTo = A[k].to; q.aggressor = p; q.callers = 0; q.inPot |= uint16_t(1 << p);
      } else if (A[k].kind == ActKind::Call) { if (x.raises == 0) q.limpers++; else q.callers++; q.inPot |= uint16_t(1 << p); }
      const uint32_t active = ~uint32_t(y.folded) & ((1u << n) - 1);
      if (popcount(active) == 1) { t[ci].kind = PfKind::FoldOut; t[ci].player = int8_t(__builtin_ctz(active)); continue; }
      int nx = -1;
      for (int j = 1; j <= n && nx < 0; j++) { int z = (p + j) % n; if (q.pending >> z & 1) nx = z; }
      if (nx >= 0 && popcount(active) == 1 + popcount(active & y.allin) && live(y, nx) >= q.lastTo - EPS && !(active & y.allin & ~(1u << nx) ? false : true)) nx = -1;
      if (nx < 0) {
        int canBet = popcount(active & ~uint32_t(y.allin));
        t[ci].kind = canBet >= 2 ? PfKind::Flop : PfKind::AllIn;
        continue;
      }
      grow(ci, nx, q);
    }
  };
  St s;
  for (int j = 0; j < n; j++) if (!(r.allin >> j & 1)) s.pending |= uint16_t(1 << j);
  s.inPot = 0;
  int first = -1;
  for (int j = 0; j < n && first < 0; j++) if (s.pending >> j & 1) first = j;
  if (first < 0) throw std::runtime_error("Blinds und Ante sind größer als die Stacks");
  grow(0, first, s);
  // Reichweiten-Nummern und Speicherlage
  for (int p = 0; p < n; p++) nLanes_[p] = 1;
  nAct_ = 0;
  for (auto &x : t) {
    if (x.kind != PfKind::Act) continue;
    x.off = uint32_t(nAct_); nAct_ += x.nAct;
    for (int a = 0; a < x.nAct; a++) {
      PfNode &k = t[x.first + a];
      for (int p = 0; p < n; p++) k.lane[p] = p == x.player ? nLanes_[p]++ : x.lane[p];
    }
  }
  lanes_ = 0;
  for (int p = 0; p < n; p++) { laneBase_[p] = lanes_; lanes_ += nLanes_[p]; }
  laneOwner_.assign(lanes_, 0);
  for (int p = 0; p < n; p++) for (int l = 0; l < nLanes_[p]; l++) laneOwner_[laneBase_[p] + l] = p;
}

float Preflop::rakeOf(float pot, bool flop, float spr) const {
  if (!flop) return 0; // ohne Flop kein Abzug
  // Auch die späteren Einsätze werden belastet: der Pot wächst nach dem Flop im Schnitt weiter
  const float grown = pot * (1 + 0.8f * std::min(1.f, spr / 4));
  float r = grown * cfg.rake;
  if (cfg.rakeCap > 0) r = std::min(r, cfg.rakeCap);
  if (cfg.drop > 0 && cfg.dropFrom > 0) r += cfg.drop * std::clamp(grown / cfg.dropFrom - 0.5f, 0.f, 1.f);
  return std::min(r, 0.5f * pot);
}

void Preflop::buildLeaves() {
  const int n = cfg.n;
  leaves_.clear(); leafOff_.clear();
  laneUse_.assign(lanes_, 0);
  size_t off = 0;
  for (size_t i = 0; i < t.size(); i++) {
    PfNode &x = t[i];
    if (x.kind == PfKind::Act) continue;
    Leaf L; L.node = int(i);
    float mx = 0, second = 0;
    for (int p = 0; p < n; p++) { L.pot += x.put[p]; if (x.put[p] > mx) { second = mx; mx = x.put[p]; } else second = std::max(second, x.put[p]); if (!(x.folded >> p & 1)) L.who[L.k++] = int8_t(p); }
    // nach Position nach dem Flop ordnen
    std::sort(L.who, L.who + L.k, [&](int a, int b) { return postOrder(a) < postOrder(b); });
    float eff = 1e9f; // kleinster relevanter Reststack
    { std::vector<float> left; for (int k = 0; k < L.k; k++) left.push_back(cfg.stack[L.who[k]] - x.put[L.who[k]]); std::sort(left.rbegin(), left.rend()); eff = left.size() > 1 ? left[1] : 0; }
    const float spr = eff / std::max(0.1f, L.pot);
    L.net = L.pot - rakeOf(L.pot, x.kind != PfKind::FoldOut, x.kind == PfKind::Flop ? spr : 0);
    if (x.kind == PfKind::Flop) {
      for (int k = 0; k < L.k; k++) {
        Leaf::Side s; s.c0.assign(HP, 0.f);
        const int role = k == L.k - 1 ? 1 : k == 0 ? 0 : 2;
        double w[PM_TERMS], f[PM_TERMS];
        postflopTerms(role, spr, w);
        s.d0.assign(HP, 0.f);
        for (int h = 0; h < NCLASS; h++) {
          double fix = 0, mv = 0; // ohne und mit Range-Vorteil g
          pmTerms(h, 0, L.k - 1, 0, f); for (int i = 0; i < PM_CLASS; i++) fix += w[i] * f[i];
          pmTerms(h, 0, L.k - 1, 1, f); for (int i = PM_CLASS; i < PM_TERMS; i++) mv += w[i] * f[i];
          s.c0[h] = float(fix); s.d0[h] = float(mv);
        }
        s.c1 = float(w[1]); s.c2 = float(w[2]); s.c3 = float(w[3]); s.d1 = float(w[PM_CLASS + 1]); s.d2 = float(w[PM_CLASS + 2]);
        L.side.push_back(std::move(s));
      }
    }
    if (x.kind == PfKind::AllIn) {
      // Haupt- und Nebenpots
      std::vector<float> lv; for (int k = 0; k < L.k; k++) lv.push_back(bet(x, L.who[k]));
      std::sort(lv.begin(), lv.end()); lv.erase(std::unique(lv.begin(), lv.end(), [](float a, float b) { return b - a < 1e-3f; }), lv.end());
      float prev = 0; const float keep = L.net / L.pot;
      for (float l : lv) {
        Leaf::Layer y; y.amount = 0; y.who = 0;
        for (int p = 0; p < n; p++) y.amount += std::max(0.f, std::min(bet(x, p), l) - prev) + (l == lv.front() ? dead(p) : 0.f);
        for (int k = 0; k < L.k; k++) if (bet(x, L.who[k]) >= l - 1e-3f) y.who |= uint16_t(1 << L.who[k]);
        if (popcount(y.who) > 1) y.amount *= keep;
        if (l == lv.back()) for (int p = 0; p < n; p++) y.amount += std::max(0.f, bet(x, p) - l);
        L.layers.push_back(y); prev = l;
      }
    }
    if (icm_) {
      // Nutzen jedes Spielers, wenn der Gewinner den ganzen Pot bekommt
      L.util.assign(size_t(n) * n, 0.f);
      std::vector<double> before; for (int p = 0; p < n; p++) before.push_back(cfg.stack[p]);
      for (float o : cfg.others) before.push_back(o);
      static thread_local std::vector<double> baseV; baseV = icmValues(before, cfg.payouts);
      double tot = 0, pay = 0; for (double b : before) tot += b;
      for (size_t k = 0; k < std::min(before.size(), cfg.payouts.size()); k++) pay += cfg.payouts[k];
      const double scale = pay > 0 ? tot / pay : 1; // Preisgeld in bb umrechnen
      for (int k = 0; k < L.k; k++) {
        const int w = L.who[k];
        std::vector<double> st = before;
        for (int p = 0; p < n; p++) st[p] -= x.put[p];
        // der Gewinner bekommt von jedem höchstens seinen eigenen Einsatz
        double got = 0; for (int p = 0; p < n; p++) { const double m = std::min(bet(x, p), bet(x, w)) + dead(p); got += m; if (p != w) st[p] += x.put[p] - m; }
        st[w] += got;
        auto v = icmValues(st, cfg.payouts);
        for (int p = 0; p < n; p++) L.util[size_t(p) * n + w] = float((v[p] - baseV[p]) * scale);
      }
    }
    for (int p = 0; p < n; p++) {
      uint8_t &u = laneUse_[laneBase_[p] + x.lane[p]];
      u |= 1;
      if (!(x.folded >> p & 1) && x.kind != PfKind::FoldOut) u |= 2;
    }
    x.leaf = int(leaves_.size());
    leafOff_.push_back(off); off += size_t(icm_ ? n : L.k) * HP;
    leaves_.push_back(std::move(L));
  }
  // eigener Fold: Masse der Gegner am Fold-Knoten
  for (auto &x : t) if (x.kind == PfKind::Act) for (int p = 0; p < n; p++) if (p != x.player) laneUse_[laneBase_[p] + x.lane[p]] |= 1;
  leafV_.resize(std::max<size_t>(off, 8));
}

// Näherungen, die der Compiler gut in Vektoren übersetzen kann
static inline float fastLog(float x) {
  union { float f; uint32_t i; } v{x};
  float e = float(int(v.i >> 23) - 127);
  v.i = (v.i & 0x7FFFFF) | 0x3F800000;
  float m = v.f;
  return 0.69314718f * (e + (-2.7868f + (4.0470f + (-1.6054f + (0.3869f - 0.0417f * m) * m) * m) * m)) + 0.0001f;
}
static inline float fastExp(float x) {
  x = std::min(std::max(x, -20.f), 20.f) * 1.44269504f;
  float f = std::floor(x), r = x - f;
  union { uint32_t i; float f; } v;
  v.i = uint32_t(int(f) + 127) << 23;
  return v.f * (1.f + r * (0.6951786f + r * (0.2276124f + r * 0.0772090f)));
}

// Equity gegen zwei Gegner, wie equityThree(), nur schneller
static void three(const float *e1, const float *e2, float *out) {
  static const auto C = [] {
    struct T { float c[4], cls[HP]; } T{};
    const float *k = multiwayCoef();
    T.c[0] = k[1]; T.c[1] = k[2]; T.c[2] = k[3]; T.c[3] = k[8];
    double f[M3_FEATURES];
    for (int h = 0; h < NCLASS; h++) {
      m3Features(h, 0.5, 0.5, f); // nur die Anteile, die an der Klasse hängen
      T.cls[h] = float(k[0] * f[0] + k[4] * f[4] + k[5] * f[5] + k[6] * f[6] + k[7] * f[7]);
    }
    return T;
  }();
  for (int h = 0; h < HP; h++) {
    float x = std::min(std::max(e1[h], 0.01f), 0.99f), y = std::min(std::max(e2[h], 0.01f), 0.99f);
    float a = fastLog(x) - fastLog(1 - x), b = fastLog(y) - fastLog(1 - y), s = a + b;
    float z = C.cls[h] + C.c[0] * s + C.c[1] * a * b + C.c[2] * std::fabs(a - b) + C.c[3] * s * s;
    float w = fastExp(z);
    out[h] = w / (1 + w);
  }
}

struct PairTables {
  // Zeile = eigene Klasse, Spalte = Klasse des Gegners; Masse auf 1 normiert. Streifen wie in Kernels::strips
  Buffer<float> P, E; float w[HP] = {};
  PairTables() : P(size_t(HP) * NCLASS), E(size_t(HP) * NCLASS) {
    for (size_t i = 0; i < size_t(HP) * NCLASS; i++) P[i] = E[i] = 0;
    for (int a = 0; a < NCLASS; a++) {
      double s = 0; for (int b = 0; b < NCLASS; b++) s += classPairs(a, b);
      for (int b = 0; b < NCLASS; b++) { const float q = float(classPairs(a, b) / s); const size_t at = (size_t(a / 16) * NCLASS + b) * 16 + a % 16; P[at] = q; E[at] = q * classEquity(a, b); }
      w[a] = float(COMBO.clsCount[a]) / NCOMBO;
    }
  }
};
static const PairTables &pairTables() { static const PairTables T; return T; }

// Ein Durchgang lernt abwechselnd für die Hälfte der Spieler. Bei den anderen
// bleiben Strategie, Reichweite und Gegnermasse gleich, das spart fast die halbe Arbeit.
void Preflop::iterate(Pool &pool, bool final) {
  const int n = cfg.n;
  const PairTables &PT = pairTables();
  iter_++;
  auto learns = [&](int p) { return final || (iter_ + p) % 2 == 0; };
  auto moved = [&](int p) { return final || iter_ == 1 || (iter_ + p) % 2 == 1; };
  // 1. Strategien und Reichweiten (Eltern stehen vor ihren Kindern)
  const float eps = cfg.tremble;
  pool.run(n, [&](int p, int) {
    if (!moved(p)) return;
    std::fill_n(reach_.data() + size_t(laneBase_[p]) * HP, NCLASS, 1.f);
    for (auto &x : t) {
      if (x.kind != PfKind::Act || x.player != p) continue;
      const int A = x.nAct;
      float *cur = cur_.data() + size_t(x.off) * HP;
      K->match32((final ? avg_ : reg_).data() + size_t(x.off) * HP, A, HP, cur);
      const float *mine = reach_.data() + size_t(laneBase_[p] + x.lane[p]) * HP;
      const float *q = q_.data() + size_t(x.off) * HP;
      for (int a = 0; a < A; a++) {
        float *o = reach_.data() + size_t(laneBase_[p] + t[x.first + a].lane[p]) * HP;
        const float *c = cur + size_t(a) * HP, *s = q + size_t(a) * HP;
        for (int h = 0; h < HP; h++) o[h] = mine[h] * ((1 - eps) * c[h] + eps * s[h]);
      }
    }
  });
  // 2. Gegnermasse und Equity je Reichweite
  std::vector<std::pair<int, bool>> todo; // Reihe, Equity?
  for (int e = 0; e < 2; e++) for (int p = 0; p < n; p++) if (moved(p)) for (int l = laneBase_[p]; l < laneBase_[p] + nLanes_[p]; l++) if (laneUse_[l] >> e & 1) todo.push_back({l, e == 1});
  const int CH = 24;
  pool.run((int(todo.size()) + CH - 1) / CH, [&](int ci, int) {
    const size_t z = std::min(todo.size(), size_t(ci + 1) * CH);
    for (size_t i = size_t(ci) * CH; i < z;) {
      const float *in[CH]; float *out[CH]; int k = 0; const bool eq = todo[i].second;
      for (; i < z && todo[i].second == eq; i++, k++) { in[k] = reach_.data() + size_t(todo[i].first) * HP; out[k] = (eq ? eqm_ : mass_).data() + size_t(todo[i].first) * HP; }
      K->strips((eq ? PT.E : PT.P).data(), NCLASS, HP / 16, in, out, k);
    }
  });
  auto massOf = [&](int p, const PfNode &x) { return mass_.data() + size_t(laneBase_[p] + x.lane[p]) * HP; };
  auto product = [&](int p, const PfNode &x, float *M) {
    std::fill(M, M + HP, 1.f);
    for (int j = 0; j < n; j++) if (j != p) K->mul(M, massOf(j, x), M, HP);
  };
  // 3. Werte an den Enden
  pool.run(int((leaves_.size() + 63) / 64), [&](int ci, int) {
    alignas(64) float M[HP], e[PF_MAXP][HP], s[PF_MAXP][HP], tmp[HP];
    for (size_t li = size_t(ci) * 64; li < std::min(leaves_.size(), size_t(ci + 1) * 64); li++) {
      const Leaf &L = leaves_[li]; const PfNode &x = t[L.node];
      float *V = leafV_.data() + leafOff_[li];
      if (!icm_) { bool any = false; if (x.kind == PfKind::FoldOut) any = learns(x.player); else for (int k = 0; k < L.k; k++) any |= learns(L.who[k]); if (!any) continue; }
      if (x.kind == PfKind::FoldOut) {
        const int w = x.player;
        if (icm_) { for (int p = 0; p < n; p++) { product(p, x, M); float u = L.util[size_t(p) * n + w]; for (int h = 0; h < HP; h++) V[size_t(p) * HP + h] = M[h] * u; } }
        else { product(w, x, M); const float u = L.net - x.put[w]; for (int h = 0; h < HP; h++) V[h] = M[h] * u; }
        continue;
      }
      // Equity jedes aktiven Spielers gegen die übrigen
      auto equityVs = [&](int p, uint16_t opp, float *out) {
        bool first = true;
        for (int j = 0; j < n; j++) {
          if (!(opp >> j & 1) || j == p) continue;
          const float *m = massOf(j, x), *q = eqm_.data() + size_t(laneBase_[j] + x.lane[j]) * HP;
          float *z = first ? out : tmp;
          for (int h = 0; h < HP; h++) z[h] = m[h] > 1e-20f ? q[h] / m[h] : 0.5f;
          if (!first) { float c[HP]; three(out, tmp, c); std::memcpy(out, c, sizeof c); }
          first = false;
        }
      };
      uint16_t act = 0; for (int k = 0; k < L.k; k++) act |= uint16_t(1 << L.who[k]);
      float avgS[PF_MAXP] = {}, mAll[PF_MAXP][HP];
      auto average = [&](int p, const float *m, const float *v) {
        const float *r = reach_.data() + size_t(laneBase_[p] + x.lane[p]) * HP;
        double a = 0, b = 0;
        for (int h = 0; h < NCLASS; h++) { double q = double(PT.w[h]) * r[h] * m[h]; a += q * v[h]; b += q; }
        return b > 1e-30 ? float(a / b) : 1.f / float(L.k);
      };
      for (int k = 0; k < L.k; k++) product(L.who[k], x, mAll[k]);
      if (x.kind == PfKind::Flop || icm_ || L.layers.size() == 1) {
        float sum = 0, own[PF_MAXP] = {}, all = 0;
        for (int k = 0; k < L.k; k++) { equityVs(L.who[k], act, e[k]); if (x.kind == PfKind::Flop) all += own[k] = average(L.who[k], mAll[k], e[k]); }
        for (int k = 0; k < L.k; k++) {
          const int p = L.who[k];
          if (x.kind == PfKind::Flop) {
            const Leaf::Side &S = L.side[k];
            const float g = std::clamp(float(L.k) * own[k] / std::max(all, 1e-6f) - 1, -0.6f, 0.6f); // Vorteil der eigenen Range
            for (int h = 0; h < HP; h++) { float q = e[k][h]; s[k][h] = std::max(0.f, q + S.c0[h] + q * (S.c1 + q * (S.c2 + q * S.c3)) + g * (S.d0[h] + q * (S.d1 + q * S.d2))); }
          } else std::memcpy(s[k], e[k], sizeof s[k]);
          avgS[k] = average(p, mAll[k], s[k]); sum += avgS[k];
        }
        // Zusammen gibt es genau einen Pot
        const float f = sum > 0.05f ? 1 / sum : 1.f;
        for (int k = 0; k < L.k; k++) { for (int h = 0; h < HP; h++) s[k][h] *= f; avgS[k] *= f; }
        if (!icm_) {
          for (int k = 0; k < L.k; k++) { const float put = x.put[L.who[k]]; float *v = V + size_t(k) * HP; for (int h = 0; h < HP; h++) v[h] = mAll[k][h] * (s[k][h] * L.net - put); }
        } else {
          for (int p = 0; p < n; p++) {
            int me = -1; for (int k = 0; k < L.k; k++) if (L.who[k] == p) me = k;
            float *v = V + size_t(p) * HP;
            float lose = 0, rest = 0;
            for (int k = 0; k < L.k; k++) if (k != me) { lose += avgS[k] * L.util[size_t(p) * n + L.who[k]]; rest += avgS[k]; }
            lose = rest > 1e-9f ? lose / rest : 0;
            if (me < 0) { product(p, x, M); for (int h = 0; h < HP; h++) v[h] = M[h] * lose; }
            else { const float win = L.util[size_t(p) * n + p]; for (int h = 0; h < HP; h++) { float q = std::min(1.f, s[me][h]); v[h] = mAll[me][h] * (q * win + (1 - q) * lose); } }
          }
        }
        continue;
      }
      // All-in mit Nebenpots
      for (int k = 0; k < L.k; k++) { float *v = V + size_t(k) * HP; const float put = x.put[L.who[k]]; for (int h = 0; h < HP; h++) v[h] = -put * mAll[k][h]; }
      for (const auto &y : L.layers) {
        float sum = 0;
        for (int k = 0; k < L.k; k++) {
          if (!(y.who >> L.who[k] & 1)) continue;
          if (popcount(y.who) == 1) std::fill(s[k], s[k] + HP, 1.f); else equityVs(L.who[k], y.who, s[k]);
          sum += average(L.who[k], mAll[k], s[k]);
        }
        const float f = sum > 0.05f ? y.amount / sum : y.amount;
        for (int k = 0; k < L.k; k++) if (y.who >> L.who[k] & 1) { float *v = V + size_t(k) * HP; for (int h = 0; h < HP; h++) v[h] += mAll[k][h] * s[k][h] * f; }
      }
    }
  });
  // 4. Rückwärts durch den Baum, je Spieler
  const float T = float(iter_), dPos = T * T / (T * T + 1), dNeg = 0.8f, dAvg = std::pow(T / (T + 1), 6.f);
  const bool refreshQ = final || iter_ % 5 == 0 || iter_ < 10;
  value_.resize(n);
  pool.run(n, [&](int p, int) {
    if (!learns(p)) return;
    static thread_local Arena arena(1 << 22);
    ArenaScope scope(arena);
    std::vector<float *> v(t.size(), nullptr);
    std::vector<uint8_t> dead(t.size(), 0); // hinter dem eigenen Fold
    if (!icm_) for (size_t i = 1; i < t.size(); i++) dead[i] = dead[t[i].parent] || (t[t[i].parent].folded >> p & 1);
    float M[HP];
    // Freie Plätze wiederverwenden: rückwärts werden Kinder direkt vor den Eltern verbraucht
    std::vector<float *> freeList;
    auto get = [&] { if (!freeList.empty()) { float *z = freeList.back(); freeList.pop_back(); return z; } return arena.alloc(HP); };
    std::vector<uint8_t> owned(t.size(), 0);
    for (int i = int(t.size()) - 1; i >= 0; i--) {
      const PfNode &x = t[i];
      if (dead[i]) continue;
      if (!icm_ && (x.folded >> p & 1)) { // gerade gefoldet
        product(p, x, M); v[i] = get(); owned[i] = 1; const float put = -x.put[p]; for (int h = 0; h < HP; h++) v[i][h] = put * M[h];
        continue;
      }
      if (x.kind != PfKind::Act) {
        const Leaf &L = leaves_[x.leaf];
        size_t k = size_t(p);
        if (!icm_) { k = 0; if (x.kind != PfKind::FoldOut) while (L.who[k] != p) k++; }
        v[i] = leafV_.data() + leafOff_[x.leaf] + k * HP;
        continue;
      }
      const int A = x.nAct;
      const float *kid[16];
      for (int a = 0; a < A; a++) kid[a] = v[x.first + a];
      float *o = get(); owned[i] = 1; v[i] = o;
      if (x.player != p) {
        std::memcpy(o, kid[0], sizeof(float) * HP);
        for (int a = 1; a < A; a++) K->add(o, kid[a], HP);
      } else {
        float *cur = cur_.data() + size_t(x.off) * HP;
        if (refreshQ) { // Wert jeder Aktion in bb, daraus die weiche Auswahl für seltene Züge
          product(p, x, M);
          float *q = q_.data() + size_t(x.off) * HP;
          float best[HP]; std::fill(best, best + HP, -1e9f);
          for (int a = 0; a < A; a++) for (int h = 0; h < HP; h++) { float e = M[h] > 1e-25f ? kid[a][h] / M[h] : 0.f; q[size_t(a) * HP + h] = e; best[h] = std::max(best[h], e); }
          if (final) for (int a = 0; a < A; a++) for (int h = 0; h < NCLASS; h++) { const size_t at = (size_t(x.off) + a) * NCLASS + h; ev_[at] = int16_t(std::lround(std::clamp(q[size_t(a) * HP + h] * 64.f, -32700.f, 32700.f))); sigma_[at] = uint16_t(std::lround(std::clamp(cur[size_t(a) * HP + h], 0.f, 1.f) * 65535)); }
          float sum[HP] = {};
          for (int a = 0; a < A; a++) for (int h = 0; h < HP; h++) { float &z = q[size_t(a) * HP + h]; z = fastExp((z - best[h]) * (1 / 0.25f)); sum[h] += z; }
          for (int a = 0; a < A; a++) for (int h = 0; h < HP; h++) q[size_t(a) * HP + h] /= sum[h];
        }
        if (final) K->mix(cur, kid, o, A, HP);
        else K->update32(reg_.data() + size_t(x.off) * HP, avg_.data() + size_t(x.off) * HP, cur, kid, o, A, HP, dPos, dNeg, dAvg, nullptr);
      }
      for (int a = 0; a < A; a++) if (owned[x.first + a]) freeList.push_back(v[x.first + a]);
    }
    double s = 0; for (int h = 0; h < NCLASS; h++) s += double(PT.w[h]) * v[0][h];
    value_[p] = s;
  });
  if (final) {
    // Wahrscheinlichkeit jedes Knotens ohne Kartenabhängigkeit
    prob_.assign(t.size(), 0); prob_[0] = 1;
    for (size_t i = 0; i < t.size(); i++) {
      const PfNode &x = t[i];
      if (x.kind != PfKind::Act) continue;
      const float *mine = reach_.data() + size_t(laneBase_[x.player] + x.lane[x.player]) * HP;
      double m = 0; for (int h = 0; h < NCLASS; h++) m += double(PT.w[h]) * mine[h];
      for (int a = 0; a < x.nAct; a++) {
        const float *r = reach_.data() + size_t(laneBase_[x.player] + t[x.first + a].lane[x.player]) * HP;
        double q = 0; for (int h = 0; h < NCLASS; h++) q += double(PT.w[h]) * r[h];
        prob_[x.first + a] = m > 0 ? float(prob_[i] * q / m) : 0;
      }
    }
  }
}

void Preflop::solve(Pool &pool, const std::function<bool(int, int)> &progress) {
  const size_t v = std::max<size_t>(nAct_ * HP, 8);
  reg_.resize(v); avg_.resize(v); cur_.resize(v); q_.resize(v);
  for (size_t i = 0; i < v; i++) q_[i] = 0.4f;
  reach_.resize(size_t(lanes_) * HP); mass_.resize(size_t(lanes_) * HP); eqm_.resize(size_t(lanes_) * HP);
  sigma_.assign(nAct_ * NCLASS, 0); ev_.assign(nAct_ * NCLASS, 0);
  iter_ = 0;
  for (int i = 0; i < cfg.iterations; i++) {
    iterate(pool, false);
    if (progress && !progress(i + 1, cfg.iterations)) throw std::runtime_error("abgebrochen");
  }
  iterate(pool, true);
  for (auto *b : {&reg_, &avg_, &cur_, &q_, &reach_, &mass_, &eqm_, &leafV_}) b->release();
}

void Preflop::played(int node, int a, float *out) const {
  const PfNode &x = t[node];
  for (int h = 0; h < NCLASS; h++) {
    float best = -1e9f; for (int k = 0; k < x.nAct; k++) best = std::max(best, ev(node, k, h));
    float s = 0, mine = 0;
    for (int k = 0; k < x.nAct; k++) { float z = std::exp((ev(node, k, h) - best) / 0.25f); s += z; if (k == a) mine = z; }
    const float e = std::max(cfg.tremble, 0.04f);
    out[h] = (1 - e) * freq(node, a, h) + e * mine / s;
  }
}

std::string Preflop::history(int node) const {
  std::string s;
  for (int i = node; i > 0; i = t[i].parent) {
    char b[48]; const PfNode &p = t[t[i].parent];
    if (t[i].act.kind == ActKind::Raise) std::snprintf(b, sizeof b, "%s r%g%s ", pos(p.player).c_str(), std::round(t[i].act.to * 100) / 100, t[i].act.allin ? " allin" : "");
    else std::snprintf(b, sizeof b, "%s %s ", pos(p.player).c_str(), t[i].act.kind == ActKind::Fold ? "f" : t[i].act.kind == ActKind::Call ? "c" : "x");
    s = b + s;
  }
  return s;
}

int Preflop::child(int node, const Act &a) const {
  const PfNode &x = t[node];
  if (x.kind != PfKind::Act) return -1;
  int best = -1; double bd = 1e18;
  for (int k = 0; k < x.nAct; k++) {
    const Act &y = t[x.first + k].act;
    const bool agg = a.kind == ActKind::Raise || a.kind == ActKind::Bet;
    if (agg != (y.kind == ActKind::Raise)) continue;
    if (!agg && a.kind != y.kind) continue;
    double d = agg ? std::fabs(std::log(std::max(0.1f, a.to) / std::max(0.1f, y.to))) : 0;
    if (d < bd) { bd = d; best = x.first + k; }
  }
  return best;
}

// ---- Datei -------------------------------------------------------------------
static const char MAGIC[8] = {'P', 'S', 'P', 'F', '0', '0', '0', '4'};
bool Preflop::save(const std::string &path) const {
  if (sigma_.empty()) return false;
  std::string o(MAGIC, 8);
  auto put = [&](const void *p, size_t k) { o.append(static_cast<const char *>(p), k); };
  std::string key = cfg.key(); uint32_t kl = uint32_t(key.size()), nn = uint32_t(t.size()), na = uint32_t(nAct_);
  put(&kl, 4); put(key.data(), kl); put(&nn, 4); put(&na, 4);
  for (double v : value_) { float f = float(v); put(&f, 4); }
  for (float p : prob_) put(&p, 4);
  put(sigma_.data(), sigma_.size() * 2); put(ev_.data(), ev_.size() * 2);
  return writeFile(path, o);
}

bool Preflop::load(const std::string &path) {
  std::string in;
  if (!readFile(path, in) || in.size() < 20 || std::memcmp(in.data(), MAGIC, 8)) return false;
  size_t at = 8;
  auto get = [&](void *p, size_t k) { if (at + k > in.size()) return false; std::memcpy(p, in.data() + at, k); at += k; return true; };
  uint32_t kl = 0, nn = 0, na = 0;
  if (!get(&kl, 4) || kl > 4096) return false;
  std::string key(kl, 0);
  if (!get(key.data(), kl) || key != cfg.key() || !get(&nn, 4) || !get(&na, 4) || nn != t.size() || na != nAct_) return false;
  value_.assign(cfg.n, 0);
  for (double &v : value_) { float f; if (!get(&f, 4)) return false; v = f; }
  prob_.resize(nn);
  if (!get(prob_.data(), size_t(nn) * 4)) return false;
  sigma_.resize(size_t(na) * NCLASS); ev_.resize(sigma_.size());
  if (!get(sigma_.data(), sigma_.size() * 2) || !get(ev_.data(), ev_.size() * 2)) { sigma_.clear(); return false; }
  return true;
}

} // namespace ps
