#include "quick.hpp"
#include "platform.hpp"
#include <deque>

namespace ps {

static constexpr float EPS = 1e-4f;

Quick::Quick(const QuickConfig &c) : cfg(c) {
  n = int(cfg.range.size());
  if (n < 2 || n > QMAXP) throw std::runtime_error("Schnell-Solver: 2 bis 6 Spieler");
  if (int(cfg.rem.size()) != n) throw std::runtime_error("Schnell-Solver: Stacks fehlen");
  street = int(cfg.board.size()) - 3;
  levels_ = std::min(2 - street, n <= 3 ? 2 : 1);
  noBets_ = n > 4;
  double t0 = nowSeconds();
  buildHands();
  buildTree();
  buildTemplates();
  buildLeaves();
  buildRunouts();
  buildShare();
  setupSec = nowSeconds() - t0;
}

void Quick::buildHands() {
  uint64_t bm = maskOf(cfg.board.data(), int(cfg.board.size()));
  for (int p = 0; p < n; p++) {
    at[p].assign(NCOMBO, -1);
    for (int i = 0; i < NCOMBO; i++) {
      if (cfg.range[p].w[i] <= 0) continue;
      if ((cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i])) & bm) continue;
      int h = int(combo[p].size());
      at[p][i] = int16_t(h);
      combo[p].push_back(uint16_t(i));
      c1_[p].push_back(COMBO.c1[i]); c2_[p].push_back(COMBO.c2[i]);
      w_[p].push_back(cfg.range[p].w[i]);
      with_[p][COMBO.c1[i]].push_back(uint16_t(h));
      with_[p][COMBO.c2[i]].push_back(uint16_t(h));
    }
    M[p] = int(combo[p].size());
    if (!M[p]) throw std::runtime_error("Schnell-Solver: leere Range");
    H[p] = int(roundUp(M[p], 8));
    combo[p].resize(H[p], 0xFFFF); c1_[p].resize(H[p], 0); c2_[p].resize(H[p], 0); w_[p].resize(H[p], 0.f);
  }
  for (int p = 0; p < n; p++)
    for (int i = 0; i < n; i++) {
      if (i == p) continue;
      same_[p][i].assign(H[p], int16_t(H[i]));
      for (int h = 0; h < M[p]; h++) { int o = at[i][combo[p][h]]; if (o >= 0) same_[p][i][h] = int16_t(o); }
    }
  int mh = 0; for (int p = 0; p < n; p++) mh = std::max(mh, H[p]);
  Buffer<float> work((size_t(mh) * 3 + 16) * 8);
  for (int p = 0; p < n; p++) {
    inv_[p].assign(H[p], 0.f); wt_[p].assign(H[p], 0.f);
    std::vector<double> prod(H[p], 1.0);
    std::vector<float> A(H[p]);
    for (int i = 0; i < n; i++) {
      if (i == p) continue;
      const float *in = w_[i].data(); float *out = A.data();
      K->blockers(&in, 1, {c1_[i].data(), c2_[i].data(), H[i], M[i]}, {c1_[p].data(), c2_[p].data(), H[p], M[p]}, same_[p][i].data(), &out, work.data());
      for (int h = 0; h < H[p]; h++) prod[h] *= std::max(0.f, A[h]);
    }
    for (int h = 0; h < M[p]; h++) if (prod[h] > 1e-20) { inv_[p][h] = float(1 / prod[h]); wt_[p][h] = w_[p][h] * inv_[p][h]; }
  }
}

// ---- Setzbaum der aktuellen Straße ----------------------------------------
void Quick::buildTree() {
  struct Builder {
    Quick &q; const QuickConfig &c; std::vector<QNode> &t; int n;
    int nextActor(const QNode &x, int from) const {
      for (int k = 1; k <= n; k++) { int j = (from + k) % n; if ((x.active >> j & 1) && c.rem[j] - x.put[j] > EPS) return j; }
      return -1;
    }
    // pending: wie viele Spieler noch handeln müssen, bets: Einsätze bisher
    void grow(int i, int actor, int pending, int bets, float lastInc, int step) {
      const QNode x = t[i];
      const float left = c.rem[actor] - x.put[actor];
      float maxPut = 0, pot = c.pot, cap = 0;
      for (int j = 0; j < n; j++) {
        maxPut = std::max(maxPut, x.put[j]); pot += x.put[j];
        if (j != actor && (x.active >> j & 1)) cap = std::max(cap, c.rem[j]);
      }
      cap = std::min(cap, c.rem[actor]);
      const float toCall = maxPut - x.put[actor];
      const bool onPath = x.onPath && step < int(c.path.size());
      const Act real = onPath ? c.path[step] : Act{};
      const bool hero = actor == c.hero;
      struct Kid { Act a; float put; bool path; };
      std::vector<Kid> kids;
      if (toCall <= EPS) kids.push_back({{ActKind::Check, false, x.put[actor]}, x.put[actor], onPath && real.kind == ActKind::Check});
      else {
        kids.push_back({{ActKind::Fold, false, x.put[actor]}, x.put[actor], onPath && real.kind == ActKind::Fold});
        float to = std::min(maxPut, c.rem[actor]);
        kids.push_back({{ActKind::Call, to >= c.rem[actor] - EPS, to}, to, onPath && real.kind == ActKind::Call});
      }
      std::vector<std::pair<float, bool>> sizes; // Betrag, gespielte Größe
      if (cap > maxPut + EPS && left > toCall + EPS) {
        const bool realBet = onPath && (real.kind == ActKind::Bet || real.kind == ActKind::Raise);
        auto push = [&](float to, bool isReal) {
          float mn = maxPut + std::max(lastInc, 0.02f * c.pot);
          if (!isReal) to = std::max(to, mn);
          if (to >= cap - EPS || (!isReal && cap - to < c.forceAllin * (pot + toCall + 2 * (to - maxPut)))) to = cap;
          if (to > maxPut + EPS) sizes.push_back({to, isReal});
        };
        if (realBet) push(real.to, true);
        if (toCall <= EPS && bets == 0) {
          const auto &L = hero ? c.heroBets : c.villainBets;
          const size_t most = n == 2 || (hero && x.onPath && n == 3) ? 9 : 1; // mehr Spieler: weniger Größen
          if (!realBet || hero) for (size_t k = 0; k < std::min(most, L.size()); k++) push(maxPut + L[most == 1 ? L.size() / 2 : k] * pot, false);
        } else if (!realBet || hero) {
          bool allow = bets < c.maxBets && (x.onPath || (n == 2 && (hero || c.sideRaises)));
          if (n > 3 && !(hero && x.onPath)) allow = false;
          if (allow) push(bets <= 1 ? c.raiseMult * maxPut : c.reraise * maxPut, false);
        }
        std::sort(sizes.begin(), sizes.end());
        std::vector<std::pair<float, bool>> keep;
        for (auto &s : sizes) {
          if (!keep.empty() && s.first - keep.back().first < 0.12f * (pot + toCall)) {
            if (s.second) keep.back() = s; // die gespielte Größe hat Vorrang
            else if (!keep.back().second && s.first > keep.back().first) keep.back() = s;
            continue;
          }
          keep.push_back(s);
        }
        for (auto &s : keep)
          kids.push_back({{bets > 0 ? ActKind::Raise : ActKind::Bet, s.first >= c.rem[actor] - EPS, s.first}, s.first, s.second});
      }
      int first = int(t.size());
      t[i].first = first; t[i].nAct = uint8_t(kids.size()); t[i].player = int8_t(actor); t[i].kind = QKind::Action;
      for (auto &k : kids) {
        QNode y;
        y.parent = i; y.act = k.a; y.active = x.active;
        std::copy(x.put, x.put + QMAXP, y.put);
        y.put[actor] = k.put;
        y.onPath = k.path;
        if (k.a.kind == ActKind::Fold) y.active &= uint8_t(~(1 << actor));
        t.push_back(y);
      }
      for (size_t a = 0; a < kids.size(); a++) {
        int j = first + int(a);
        const QNode y = t[j];
        bool isBet = kids[a].a.kind == ActKind::Bet || kids[a].a.kind == ActKind::Raise;
        int pend = pending - 1;
        if (isBet) { pend = 0; for (int k = 0; k < n; k++) if (k != actor && (y.active >> k & 1) && c.rem[k] - y.put[k] > EPS) pend++; }
        if (popcount(y.active) == 1) { t[j].kind = QKind::FoldOut; t[j].player = int8_t(__builtin_ctz(y.active)); continue; }
        int na = nextActor(y, actor);
        // Wer als Einziger noch Chips hat und nichts zahlen muss, handelt nicht mehr
        if (pend > 0 && na >= 0 && !isBet) {
          int canAct = 0; float mp = 0;
          for (int k = 0; k < n; k++) { mp = std::max(mp, y.put[k]); if ((y.active >> k & 1) && c.rem[k] - y.put[k] > EPS) canAct++; }
          if (canAct <= 1 && mp - y.put[na] <= EPS) pend = 0;
        }
        if (pend <= 0 || na < 0) { t[j].kind = QKind::Continue; continue; }
        grow(j, na, pend, bets + (isBet ? 1 : 0), isBet ? kids[a].put - maxPut : lastInc, step + 1);
      }
    }
  };
  tree.clear();
  QNode r;
  r.active = uint8_t((1 << n) - 1); r.onPath = true;
  tree.push_back(r);
  Builder b{*this, cfg, tree, n};
  int first = -1, cnt = 0;
  for (int j = 0; j < n; j++) if (cfg.rem[j] > EPS) { if (first < 0) first = j; cnt++; }
  if (cnt < 2) { tree[0].kind = QKind::Continue; }
  else b.grow(0, first, cnt, 0, 0, 0);
  size_t v = 0;
  for (int p = 0; p < n; p++) nLanes_[p] = 1;
  for (auto &x : tree) {
    if (x.kind != QKind::Action) continue;
    x.off = v; v += size_t(x.nAct) * H[x.player];
    for (int a = 0; a < x.nAct; a++) {
      QNode &k = tree[x.first + a];
      for (int p = 0; p < n; p++) k.lane[p] = p == x.player ? int16_t(nLanes_[p]++) : x.lane[p];
    }
  }
  values_ = v;
  reg_.resize(std::max<size_t>(v, 8)); avg_.resize(std::max<size_t>(v, 8));
  sig_.resize(tree.size());
  for (size_t i = 0; i < tree.size(); i++) if (tree[i].kind == QKind::Action) sig_[i].resize(size_t(tree[i].nAct) * H[tree[i].player]);
  for (int p = 0; p < n; p++) {
    reach_[p].assign(nLanes_[p], std::vector<float>(H[p], 0.f));
    reach_[p][0] = w_[p];
  }
}

// ---- Vorlagen für spätere Straßen -----------------------------------------
void Quick::buildTemplates() {
  tmplData_.resize(n + 1); tmpl_.resize(n + 1);
  for (int m = 2; m <= n; m++) {
    TemplateData &T = tmplData_[m];
    int slots = 0, cont = 0;
    std::function<int(int)> check;
    std::function<int(int, int, uint8_t)> respond;
    auto add = [&](QTNode x) { T.nodes.push_back(x); return int(T.nodes.size()) - 1; };
    respond = [&](int bettor, int k, uint8_t in) -> int { // k-ter Antwortender
      if (k == m - 1) {
        QTNode x{}; x.bettor = int8_t(bettor); x.in = in;
        if (popcount(in) == 1) { x.kind = 2; x.seat = int8_t(bettor); return add(x); }
        x.kind = 1; x.cont = int16_t(cont++); T.contMask.push_back(in);
        return add(x);
      }
      int s = (bettor + 1 + k) % m;
      QTNode x{}; x.kind = 0; x.seat = int8_t(s); x.bettor = int8_t(bettor); x.in = in; x.slot = int16_t(slots++);
      int id = add(x);
      int a = respond(bettor, k + 1, uint8_t(in & ~(1 << s)));
      int b = respond(bettor, k + 1, in);
      T.nodes[id].kid[0] = int16_t(a); T.nodes[id].kid[1] = int16_t(b);
      return id;
    };
    const uint8_t all = uint8_t((1 << m) - 1);
    check = [&](int s) -> int {
      if (s == m) { QTNode x{}; x.kind = 1; x.bettor = -1; x.in = all; x.cont = int16_t(cont++); T.contMask.push_back(all); return add(x); }
      QTNode x{}; x.kind = 0; x.seat = int8_t(s); x.bettor = -1; x.in = all; x.slot = int16_t(slots++);
      int id = add(x);
      int a = check(s + 1), b = respond(s, 0, all);
      T.nodes[id].kid[0] = int16_t(a); T.nodes[id].kid[1] = int16_t(b);
      return id;
    };
    if (noBets_) { // ab fünf Spielern werden spätere Straßen nur noch ausgecheckt
      QTNode x{}; x.kind = 1; x.bettor = -1; x.in = all; x.cont = int16_t(cont++); T.contMask.push_back(all); add(x);
      slots = 1;
    } else check(0);
    T.t = {m, int(T.nodes.size()), slots, cont, T.nodes.data()};
    tmpl_[m] = T.t;
  }
}

int Quick::makeStore(int m, int level) {
  const TemplateData &T = tmplData_[m];
  const int Kc = level + 1 < levels_ ? cfg.hsLevels * 4 : cfg.riverK;
  size_t sz = size_t(T.t.nSlots) * 2 * Kc * 8;
  Buffer<float> mem(sz * 2);
  QStore s{mem.data(), mem.data() + sz, nullptr};
  storeMem_.push_back(std::move(mem));
  if (level + 1 < levels_) {
    std::vector<QStore> nx;
    for (uint8_t in : std::vector<uint8_t>(T.contMask.begin(), T.contMask.end())) nx.push_back(stores_[makeStore(popcount(in), level + 1)]);
    storeNext_.push_back(std::move(nx));
    s.next = storeNext_.back().data(); // der Inhalt des Vektors bleibt beim Verschieben liegen
  }
  stores_.push_back(s);
  return int(stores_.size()) - 1;
}

void Quick::buildLeaves() {
  std::map<uint8_t, std::vector<int>> byMask;
  for (size_t i = 0; i < tree.size(); i++)
    if (tree[i].kind == QKind::Continue) {
      tree[i].leaf = int(leaves_.size());
      leaves_.push_back(int(i));
      byMask[tree[i].active].push_back(int(i));
    }
  if (street == 2) return;
  for (auto &[mask, v] : byMask)
    for (size_t k = 0; k < v.size(); k += 8) {
      Batch b{};
      b.mask = mask; b.m = 0;
      for (int p = 0; p < n; p++) if (mask >> p & 1) b.players[b.m++] = int8_t(p);
      b.lanes = int(std::min<size_t>(8, v.size() - k));
      for (int l = 0; l < 8; l++) {
        const QNode &x = tree[v[k + size_t(l < b.lanes ? l : 0)]];
        b.leaf[l] = v[k + size_t(l < b.lanes ? l : 0)];
        float pot = cfg.pot;
        for (int p = 0; p < n; p++) {
          float mo = 0;
          for (int j = 0; j < n; j++) if (j != p) mo = std::max(mo, x.put[j]);
          float e = std::min(x.put[p], mo); // zu viel Gesetztes geht zurück
          pot += e;
          b.L.put[p][l] = e;
          b.L.rem[p][l] = std::max(0.f, cfg.rem[p] - e);
        }
        b.L.pot[l] = pot;
      }
      b.store = makeStore(b.m, 0);
      batches_.push_back(b);
    }
}

// ---- Runouts, Sortierung, Handklassen --------------------------------------
void Quick::sorted(uint64_t mask, std::vector<uint16_t> *idx, std::vector<uint16_t> *rank) const {
  static thread_local std::vector<std::pair<uint32_t, uint16_t>> v;
  v.clear();
  uint32_t vals[NCOMBO];
  for (int i = 0; i < NCOMBO; i++) {
    bool need = false;
    for (int p = 0; p < n && !need; p++) need = at[p][i] >= 0;
    if (!need) continue;
    uint64_t hm = cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i]);
    if (hm & mask) continue;
    vals[i] = evalMask(hm | mask);
    v.push_back({vals[i], uint16_t(i)});
  }
  std::sort(v.begin(), v.end());
  for (int p = 0; p < n; p++) { idx[p].clear(); rank[p].clear(); idx[p].reserve(M[p]); rank[p].reserve(M[p]); }
  uint16_t rk = 0;
  for (size_t j = 0; j < v.size(); j++) {
    if (j && v[j].first != v[j - 1].first) rk++;
    for (int p = 0; p < n; p++) {
      int h = at[p][v[j].second];
      if (h >= 0) { idx[p].push_back(uint16_t(h)); rank[p].push_back(rk); }
    }
  }
}

void Quick::strengthOf(const std::vector<uint16_t> *idx, const std::vector<uint16_t> *rank, int p, std::vector<float> &hs) const {
  hs.assign(H[p], 0.f);
  std::vector<float> S(H[p]), A(H[p]);
  static thread_local Buffer<float> work;
  int mh = 0; for (int i = 0; i < n; i++) mh = std::max(mh, H[i]);
  if (work.size() < (size_t(mh) * 3 + 16) * 8) work.resize((size_t(mh) * 3 + 16) * 8);
  for (int i = 0; i < n; i++) {
    if (i == p) continue;
    const float *in = w_[i].data(); float *so = S.data(), *ao = A.data();
    SideOrder oo{idx[i].data(), rank[i].data(), int(idx[i].size())}, po{idx[p].data(), rank[p].data(), int(idx[p].size())};
    K->showdown(&in, 1, oo, {c1_[i].data(), c2_[i].data(), H[i], M[i]}, po, {c1_[p].data(), c2_[p].data(), H[p], M[p]}, same_[p][i].data(), &so, &ao, work.data());
    for (int h = 0; h < M[p]; h++) hs[h] += A[h] > 1e-9f ? 0.5f * S[h] / A[h] / float(n - 1) : 0.f;
  }
}

static int drawClass(uint64_t board, int c1, int c2) {
  uint64_t m = board | cardBit(c1) | cardBit(c2);
  if (categoryOf(evalMask(m)) >= 4) return 0; // Straße oder besser ist fertig
  bool fd = false, nut = false;
  for (int s = 0; s < 4; s++) {
    uint32_t r = uint32_t(m >> (16 * s)) & 0x1FFF, b = uint32_t(board >> (16 * s)) & 0x1FFF;
    if (popcount(r) == 4 && popcount(b) <= 3 && r != b) {
      fd = true;
      uint32_t own = r & ~b, missing = 0x1FFF & ~b;
      if (hiBit(own) == hiBit(missing)) nut = true; // höchste noch mögliche Karte der Farbe
    }
  }
  uint32_t any = 0, bany = 0;
  for (int s = 0; s < 4; s++) { any |= uint32_t(m >> (16 * s)) & 0x1FFF; bany |= uint32_t(board >> (16 * s)) & 0x1FFF; }
  int outs = 0;
  for (int r = 0; r < 13; r++) {
    uint32_t b = 1u << r;
    if (any & b) continue;
    if (STRAIGHT.t[any | b] && !STRAIGHT.t[bany | b]) outs++;
  }
  if (nut || (fd && outs)) return 3;
  if (fd || outs >= 2) return 2;
  return outs ? 1 : 0;
}

// Gemeinsame Stärkeklassen aller Spieler auf einem fertigen Board. Zwei Hände in
// derselben Klasse gelten beim Lernen als gleich stark.
void Quick::riverClasses(Runout &r) const {
  const int Kv = cfg.valueK;
  int ranks = 0; for (int p = 0; p < n; p++) if (!r.rank[p].empty()) ranks = std::max(ranks, int(r.rank[p].back()) + 1);
  std::vector<double> m(size_t(ranks), 0.0);
  for (int p = 0; p < n; p++) {
    double s = 0; for (uint16_t h : r.idx[p]) s += w_[p][h];
    if (s > 0) for (size_t k = 0; k < r.idx[p].size(); k++) m[r.rank[p][k]] += w_[p][r.idx[p][k]] / s / n;
  }
  std::vector<uint8_t> of(static_cast<size_t>(ranks)); double cum = 0;
  for (int k = 0; k < ranks; k++) { of[k] = uint8_t(std::min(Kv - 1, int((cum + 0.5 * m[k]) * Kv))); cum += m[k]; }
  std::vector<std::vector<double>> mass(n, std::vector<double>(Kv, 0.0));
  for (int p = 0; p < n; p++) {
    r.cls[p].resize(r.idx[p].size()); double s = 0;
    for (size_t k = 0; k < r.idx[p].size(); k++) { r.cls[p][k] = of[r.rank[p][k]]; mass[p][of[r.rank[p][k]]] += w_[p][r.idx[p][k]]; s += w_[p][r.idx[p][k]]; }
    double c = 0; for (double &x : mass[p]) { const double y = x; x = s > 0 ? (c + 0.5 * y) / s : 0.5; c += y; } // Anteil schlechterer Hände
  }
  for (int p = 0; p < n; p++) {
    r.strat[p].resize(Kv);
    for (int v = 0; v < Kv; v++) { double s = 0; for (int i = 0; i < n; i++) if (i != p) s += mass[i][v]; r.strat[p][v] = uint8_t(std::min(cfg.riverK - 1, int(s / (n - 1) * cfg.riverK))); }
    r.bucket[p].assign(H[p], 0);
    for (size_t k = 0; k < r.idx[p].size(); k++) r.bucket[p][r.idx[p][k]] = r.strat[p][r.cls[p][k] & 255];
  }
}

void Quick::buildRunouts() {
  if (street == 2) {
    Runout r;
    sorted(maskOf(cfg.board.data(), 5), r.idx, r.rank);
    runs_.push_back(std::move(r));
    return;
  }
  const uint64_t bm = maskOf(cfg.board.data(), int(cfg.board.size()));
  Rng rng(cfg.seed);
  std::vector<int> cs;
  for (int c = 0; c < 52; c++) if (!(bm & cardBit(c))) cs.push_back(c);
  for (size_t i = cs.size(); i > 1; i--) std::swap(cs[i - 1], cs[rng.below(uint32_t(i))]);
  const int C = int(cs.size());
  std::vector<float> hs;
  auto weigh = [&](Runout &r) { // Gewicht der Range je Klasse, wird beim Lernen in jedem Durchlauf gebraucht
    for (int p = 0; p < n; p++) {
      r.weight[p].assign(512, 0.f);
      for (size_t k = 0; k < r.idx[p].size(); k++) { const float w = wt_[p][r.idx[p][k]]; r.weight[p][r.cls[p][k] & 255] += w; r.weight[p][256 + (r.cls[p][k] >> 8)] += w; }
    }
  };
  if (street == 1) {
    for (int c : cs) {
      Runout r; r.river = c;
      sorted(bm | cardBit(c), r.idx, r.rank);
      riverClasses(r); weigh(r);
      runs_.push_back(std::move(r));
    }
  } else {
    // Umlaufender Plan: jede Karte ist gleich oft Turn und gleich oft River.
    std::vector<int> steps;
    while (int(steps.size()) < std::min(cfg.riversPerTurn, C - 1)) {
      int s = 1 + int(rng.below(uint32_t(C - 1)));
      if (std::find(steps.begin(), steps.end(), s) == steps.end()) steps.push_back(s);
    }
    std::vector<uint16_t> idx[QMAXP], rank[QMAXP];
    if (levels_ == 2) for (int c : cs) {
      TurnInfo ti;
      uint64_t tm = bm | cardBit(c);
      sorted(tm, idx, rank);
      for (int p = 0; p < n; p++) {
        strengthOf(idx, rank, p, hs);
        ti.bucket[p].assign(H[p], 0);
        for (int h = 0; h < M[p]; h++) {
          if ((cardBit(c1_[p][h]) | cardBit(c2_[p][h])) & tm) continue;
          int l = std::min(cfg.hsLevels - 1, int(hs[h] * float(cfg.hsLevels)));
          ti.bucket[p][h] = uint8_t(l * 4 + drawClass(tm, c1_[p][h], c2_[p][h]));
        }
      }
      turns_[c] = std::move(ti);
    }
    for (int s : steps)
      for (int i = 0; i < C; i++) {
        Runout r; r.turn = cs[i]; r.river = cs[(i + s) % C];
        sorted(bm | cardBit(r.turn) | cardBit(r.river), r.idx, r.rank);
        riverClasses(r);
        if (levels_ == 2) for (int p = 0; p < n; p++) { const auto &tb = turns_.at(r.turn).bucket[p]; for (size_t k = 0; k < r.idx[p].size(); k++) r.cls[p][k] |= uint16_t(tb[r.idx[p][k]] << 8); }
        weigh(r);
        if (levels_ == 1)
          for (int p = 0; p < n; p++) {
            r.with[p] = with_[p][r.turn];
            for (uint16_t h : with_[p][r.river]) if (c1_[p][h] != r.turn && c2_[p][h] != r.turn) r.with[p].push_back(h);
          }
        runs_.push_back(std::move(r));
      }
  }
}

// Bei mehreren Gegnern werden die Siegchancen multipliziert. Weil sich Karten der
// Gegner ausschließen, ist die Summe aller Anteile dann etwas größer als 1.
// Der Ausgleich wird aus den Start-Ranges bestimmt.
void Quick::buildShare() {
  for (float &s : share_) s = 1;
  if (n < 3) return;
  int mh = 0; for (int i = 0; i < n; i++) mh = std::max(mh, H[i]);
  Buffer<float> work((size_t(mh) * 3 + 16) * 8), S(mh), A(mh);
  std::vector<double> w(mh), a(mh);
  double total = 0; int cnt = 0;
  const size_t R = runs_.size(), step = std::max<size_t>(1, R / 16);
  for (size_t k = 0; k < R; k += step) {
    const Runout &r = runs_[k];
    for (int p = 0; p < n; p++) {
      std::fill(w.begin(), w.end(), 1.0); std::fill(a.begin(), a.end(), 1.0);
      for (int j = 0; j < n; j++) {
        if (j == p) continue;
        const float *in = w_[j].data(); float *so = S.data(), *ao = A.data();
        SideOrder oo{r.idx[j].data(), r.rank[j].data(), int(r.idx[j].size())}, po{r.idx[p].data(), r.rank[p].data(), int(r.idx[p].size())};
        K->showdown(&in, 1, oo, {c1_[j].data(), c2_[j].data(), H[j], M[j]}, po, {c1_[p].data(), c2_[p].data(), H[p], M[p]}, same_[p][j].data(), &so, &ao, work.data());
        for (int h = 0; h < M[p]; h++) { w[h] *= 0.5 * S[h]; a[h] *= A[h]; }
      }
      double s = 0, m = 0;
      for (uint16_t h : r.idx[p]) { s += w_[p][h] * w[h]; m += w_[p][h] * a[h]; }
      if (m > 0) total += s / m;
    }
    cnt++;
  }
  const double over = std::max(1.0, total / std::max(1, cnt));
  for (int k = 3; k <= n; k++) share_[k] = float(std::pow(over, -double((k - 1) * (k - 2)) / double((n - 1) * (n - 2))));
}

// ---- Rechnen ----------------------------------------------------------------
void Quick::rootStrategies(bool useAvg) {
  for (size_t i = 0; i < tree.size(); i++) {
    const QNode &x = tree[i];
    if (x.kind != QKind::Action) continue;
    const int p = x.player, Hp = H[p];
    const float *src = (useAvg ? avg_.data() : reg_.data()) + x.off;
    K->match32(src, x.nAct, Hp, sig_[i].data());
    if (!useAvg) if (const auto it = slip_.find(int(i)); it != slip_.end()) {
      Slip &y = it->second; const int A = x.nAct;
      if (iter_ % 8 == 0) {
        std::vector<float> best(size_t(Hp), -1e30f), sum(size_t(Hp), 0.f); const float k = 1 / (0.1f * cfg.pot);
        for (int a = 0; a < A; a++) { const float *r = src + size_t(a) * Hp; for (int h = 0; h < Hp; h++) best[h] = std::max(best[h], r[h]); }
        for (int a = 0; a < A; a++) { const float *r = src + size_t(a) * Hp; float *q = y.q.data() + size_t(a) * Hp; for (int h = 0; h < Hp; h++) { const float u = 1 + k * (best[h] - r[h]) / std::max(y.mass[h], 1e-20f), v = 1 / (u * u * u); q[h] = v; sum[h] += v; } }
        for (int a = 0; a < A; a++) { float *q = y.q.data() + size_t(a) * Hp; for (int h = 0; h < Hp; h++) q[h] *= cfg.tremble / sum[h]; }
      }
      float *g = sig_[i].data(); const float keep = 1 - cfg.tremble;
      if (iter_ >= 8) for (int k = 0; k < A * Hp; k++) g[k] = keep * g[k] + y.q[size_t(k)];
    }
    for (int a = 0; a < x.nAct; a++)
      K->mul(reach_[p][x.lane[p]].data(), sig_[i].data() + size_t(a) * Hp, reach_[p][tree[x.first + a].lane[p]].data(), Hp);
  }
}

void Quick::pass(int p, const std::vector<int> &runs, bool train) {
  static thread_local Arena arena(1 << 20);
  ArenaScope scope(arena);
  const int Hp = H[p], N = int(tree.size());
  const SideCards me{c1_[p].data(), c2_[p].data(), Hp, M[p]};
  int mh = 0; for (int i = 0; i < n; i++) mh = std::max(mh, H[i]);
  float *work = arena.alloc((size_t(mh) * 3 + 16) * 8);

  // Massen (und auf dem River die Showdown-Summen) für alle Reichweiten der Gegner
  float **A[QMAXP], **S[QMAXP];
  for (int j = 0; j < n; j++) {
    if (j == p) continue;
    const int L = nLanes_[j];
    A[j] = reinterpret_cast<float **>(arena.alloc(size_t(L) * 2));
    S[j] = reinterpret_cast<float **>(arena.alloc(size_t(L) * 2));
    const SideCards oc{c1_[j].data(), c2_[j].data(), H[j], M[j]};
    for (int k = 0; k < L; k += LANES) {
      int m = std::min(LANES, L - k);
      const float *in[LANES];
      for (int q = 0; q < m; q++) { in[q] = reach_[j][k + q].data(); A[j][k + q] = arena.alloc(Hp); S[j][k + q] = street == 2 ? arena.alloc(Hp) : nullptr; }
      if (street == 2) {
        const Runout &r = runs_[0];
        SideOrder oo{r.idx[j].data(), r.rank[j].data(), int(r.idx[j].size())}, po{r.idx[p].data(), r.rank[p].data(), int(r.idx[p].size())};
        K->showdown(in, m, oo, oc, po, me, same_[p][j].data(), S[j] + k, A[j] + k, work);
      } else K->blockers(in, m, oc, me, same_[p][j].data(), A[j] + k, work);
    }
  }
  float **cfv = reinterpret_cast<float **>(arena.alloc(size_t(N) * 2));
  for (int i = 0; i < N; i++) cfv[i] = nullptr;

  // Wie viele der Runouts sind mit der eigenen Hand überhaupt möglich?
  float *cnt = arena.alloc(Hp);
  for (int h = 0; h < Hp; h++) cnt[h] = float(runs.size());
  if (street < 2)
    for (int r : runs)
      for (int k = 0; k < 2; k++) {
        const int t = runs_[r].turn, c = k ? runs_[r].river : t;
        if (c >= 0) for (uint16_t h : with_[p][c]) if (!k || (c1_[p][h] != t && c2_[p][h] != t)) cnt[h] -= 1;
      }

  // Fortsetzung auf späteren Straßen
  if (street < 2) {
    QEnv E{};
    E.N = n; E.p = p; E.levels = levels_;
    for (int j = 0; j < n; j++) {
      E.H[j] = H[j]; E.M[j] = M[j]; E.c1[j] = c1_[j].data(); E.c2[j] = c2_[j].data();
      E.same[j] = j == p ? nullptr : same_[p][j].data();
    }
    E.wt = wt_[p].data();
    E.tmpl = tmpl_.data();
    const bool both = street == 0 && levels_ == 1; // Turn und River kommen auf einmal
    E.betFrac[0] = street == 0 ? cfg.futureBet[0] : cfg.futureBet[1];
    E.betFrac[1] = cfg.futureBet[1];
    E.K[0] = levels_ == 2 ? cfg.hsLevels * 4 : cfg.riverK; E.K[1] = cfg.riverK;
    E.corr[0] = both ? 47.f * 46 / (45 * 44) : street == 0 ? 47.f / 45 : 46.f / 44; E.corr[1] = 46.f / 44;
    std::copy(share_, share_ + QMAXP + 1, E.share);
    E.rake = cfg.rake; E.rakeCap = cfg.rakeCap; E.forceAllin = cfg.forceAllin;
    E.regDisc = regDisc_; E.avgDisc = avgDisc_; E.avgAdd = 1;
    E.train = train;
    if (pool_.empty()) pool_.resize(size_t(std::max(mh, std::max(cfg.valueK, cfg.hsLevels * 4)) + 8) * 8 * (n == 2 ? 120 : n == 3 ? 400 : 1200));
    E.pool = pool_.data(); E.poolRows = pool_.size() / 8;
    for (const Batch &b : batches_) {
      if (!(b.mask >> p & 1)) continue;
      if (!below_.empty() && std::none_of(b.leaf, b.leaf + b.lanes, [&](int l) { return below_[size_t(l)]; })) continue;
      ArenaScope s2(arena);
      const float *rows[QMAXP];
      for (int s = 0; s < b.m; s++) {
        int q = b.players[s];
        if (q == p) { rows[s] = nullptr; continue; }
        const float *cols[8];
        for (int l = 0; l < b.lanes; l++) cols[l] = reach_[q][tree[b.leaf[l]].lane[q]].data();
        float *R = arena.alloc(size_t(H[q] + 8) * 8);
        K->toRows8(cols, b.lanes, H[q], R);
        rows[s] = R;
      }
      float *dead = nullptr;
      if (b.m < n) {
        float *dc[8];
        for (int l = 0; l < b.lanes; l++) {
          dc[l] = arena.alloc(Hp);
          bool first = true;
          for (int j = 0; j < n; j++) {
            if (b.mask >> j & 1) continue;
            const float *a = A[j][tree[b.leaf[l]].lane[j]];
            if (first) std::memcpy(dc[l], a, sizeof(float) * Hp); else K->mul(dc[l], a, dc[l], Hp);
            first = false;
          }
        }
        dead = arena.alloc(size_t(Hp) * 8);
        K->toRows8(dc, b.lanes, Hp, dead);
      }
      float *sum = arena.alloc(size_t(Hp) * 8), *out = arena.alloc(size_t(Hp) * 8);
      std::memset(sum, 0, sizeof(float) * size_t(Hp) * 8);
      if (train && !exact_) {
        QTrain Q{};
        Q.p = p; Q.levels = levels_; Q.wt = wt_[p].data(); Q.Kt = levels_ == 2 ? cfg.hsLevels * 4 : 0; Q.Kr = cfg.riverK; Q.Kv = cfg.valueK;
        Q.corr = levels_ == 2 ? E.corr[0] * E.corr[1] : E.corr[0];
        Q.tmpl = tmpl_.data(); Q.betFrac[0] = E.betFrac[0]; Q.betFrac[1] = E.betFrac[1]; Q.forceAllin = E.forceAllin; Q.rake = E.rake; Q.rakeCap = E.rakeCap;
        Q.regDisc = E.regDisc; Q.avgDisc = E.avgDisc; Q.avgAdd = E.avgAdd; Q.pool = E.pool;
        for (int ri : runs) {
          const Runout &r = runs_[ri];
          for (int s = 0; s < b.m; s++) { const int j = b.players[s]; Q.c[j] = {r.idx[j].data(), r.cls[j].data(), int(r.idx[j].size()), r.strat[j].data(), r.weight[j].data()}; }
          K->qtrain(Q, b.m, b.players, b.L, stores_[size_t(b.store)], rows, sum);
        }
        // Karten der eigenen Hand schließen Gegnerhände aus: über die ganze Range ausgleichen
        float *cols[8];
        for (int l = 0; l < b.lanes; l++) cols[l] = evSum_[size_t(b.leaf[l])].data();
        K->toCols8(sum, b.lanes, Hp, cols);
        for (int l = 0; l < b.lanes; l++) for (int j = 0; j < n; j++) {
          if (j == p) continue;
          const int ln = tree[b.leaf[l]].lane[j]; const float *a = A[j][ln];
          float k = 1; if (b.mask >> j & 1) { const float t = K->sum(reach_[j][ln].data(), H[j]); k = t > 1e-20f ? 1 / t : 0; }
          float *v = cols[l]; for (int h = 0; h < Hp; h++) v[h] *= a[h] * k;
        }
        continue;
      }
      for (int ri : runs) {
        const Runout &r = runs_[ri];
        const int c0 = street == 0 ? r.turn : r.river;
        const TurnInfo *ti = levels_ == 2 ? &turns_.at(r.turn) : nullptr;
        for (int j = 0; j < n; j++) {
          E.bucket[0][j] = ti ? ti->bucket[j].data() : r.bucket[j].data();
          E.bucket[1][j] = r.bucket[j].data();
          if (both) { E.with[0][j] = r.with[j].data(); E.nWith[0][j] = int(r.with[j].size()); }
          else { E.with[0][j] = with_[j][c0].data(); E.nWith[0][j] = int(with_[j][c0].size()); }
          E.with[1][j] = with_[j][r.river].data(); E.nWith[1][j] = int(with_[j][r.river].size());
          E.order[j] = {r.idx[j].data(), r.rank[j].data(), int(r.idx[j].size())};
        }
        K->qstreet(E, 0, b.m, b.players, b.L, stores_[size_t(b.store)], rows, dead, out);
        K->add(sum, out, Hp * 8);
      }
      float *cols[8];
      for (int l = 0; l < b.lanes; l++) cols[l] = arena.alloc(Hp);
      K->toCols8(sum, b.lanes, Hp, cols);
      // Die Spalten müssen den Block überleben
      for (int l = 0; l < b.lanes; l++) std::memcpy(evSum_[size_t(b.leaf[l])].data(), cols[l], sizeof(float) * Hp);
    }
  }

  auto massProduct = [&](const QNode &x, float k, float *v) {
    bool first = true;
    for (int j = 0; j < n; j++) {
      if (j == p) continue;
      const float *a = A[j][x.lane[j]];
      if (first) for (int h = 0; h < Hp; h++) v[h] = k * a[h]; else K->mul(v, a, v, Hp);
      first = false;
    }
  };
  auto rakeOf = [&](float pot) { float r = pot * cfg.rake; return cfg.rakeCap > 0 ? std::min(r, cfg.rakeCap) : r; };

  for (int i = N - 1; i >= 0; i--) {
    const QNode &x = tree[i];
    const bool in = x.active >> p & 1;
    if (!in) {
      if (!(tree[x.parent].active >> p & 1)) continue; // liegt hinter dem eigenen Fold
      cfv[i] = arena.alloc(Hp);
      massProduct(x, -x.put[p], cfv[i]);
      K->mul(cfv[i], cnt, cfv[i], Hp);
      continue;
    }
    if (x.kind == QKind::FoldOut) {
      float pot = cfg.pot, mo = 0;
      for (int j = 0; j < n; j++) if (j != p) { pot += x.put[j]; mo = std::max(mo, x.put[j]); }
      float own = std::min(x.put[p], mo);
      cfv[i] = arena.alloc(Hp);
      massProduct(x, pot - rakeOf(pot + own), cfv[i]);
      K->mul(cfv[i], cnt, cfv[i], Hp);
      continue;
    }
    if (x.kind == QKind::Continue) {
      if (street < 2) { cfv[i] = evSum_[size_t(i)].data(); continue; }
      float pot = cfg.pot, own = 0;
      for (int j = 0; j < n; j++) {
        float mo = 0;
        for (int k = 0; k < n; k++) if (k != j) mo = std::max(mo, x.put[k]);
        float e = std::min(x.put[j], mo);
        pot += e; if (j == p) own = e;
      }
      float win = (pot - rakeOf(pot)) * share_[popcount(x.active)];
      float *v = cfv[i] = arena.alloc(Hp);
      float *w = arena.alloc(Hp), *a = arena.alloc(Hp), *d = arena.alloc(Hp);
      for (int h = 0; h < Hp; h++) { w[h] = win; a[h] = -own; d[h] = 1; }
      for (int j = 0; j < n; j++) {
        if (j == p) continue;
        const int l = x.lane[j];
        if (x.active >> j & 1) { for (int h = 0; h < Hp; h++) { w[h] *= 0.5f * S[j][l][h]; a[h] *= A[j][l][h]; } }
        else K->mul(d, A[j][l], d, Hp);
      }
      for (int h = 0; h < Hp; h++) v[h] = (w[h] + a[h]) * d[h];
      continue;
    }
    const int nA = x.nAct;
    const float *kids[64];
    for (int a = 0; a < nA; a++) kids[a] = cfv[x.first + a];
    float *v = cfv[i] = arena.alloc(Hp);
    if (x.player != p) {
      std::memcpy(v, kids[0], sizeof(float) * Hp);
      for (int a = 1; a < nA; a++) K->add(v, kids[a], Hp);
    } else if (train) {
      if (const auto it = slip_.find(i); it != slip_.end()) {
        float *m = arena.alloc(Hp); massProduct(x, 1.f, m); float *w = it->second.mass.data();
        for (int h = 0; h < Hp; h++) w[h] = w[h] * regDisc_ + m[h] * cnt[h];
      }
      K->update32(reg_.data() + x.off, avg_.data() + x.off, sig_[i].data(), kids, v, nA, Hp, regDisc_, regDisc_, avgDisc_, nullptr);
    } else {
      K->mix(sig_[i].data(), kids, v, nA, Hp);
      Values &V = values[i];
      V.sigma = sig_[i];
      V.ev.assign(size_t(nA) * Hp, 0.f);
      V.mass.assign(Hp, 0.f);
      massProduct(x, 1.f, V.mass.data());
      for (int h = 0; h < M[p]; h++) {
        float d = V.mass[h] * cnt[h];
        for (int a = 0; a < nA; a++) V.ev[size_t(a) * Hp + h] = d > 1e-20f ? kids[a][h] / d + x.put[p] : 0.f;
      }
    }
  }
  if (!train) { float *m = arena.alloc(Hp); massProduct(tree[0], 1.f, m); storeRoot(p, cfv[0], cnt, m); }
}

void Quick::storeRoot(int p, const float *v, const float *cnt, const float *mass) {
  rootEv[p].assign(H[p], 0.f); rootMass_[p].assign(H[p], 0.f);
  for (int h = 0; h < M[p]; h++) { double d = double(mass[h]) * cnt[h]; if (d > 1e-20) { rootEv[p][h] = float(v[h] / d); rootMass_[p][h] = mass[h]; } }
}

void Quick::solve() {
  double t0 = nowSeconds();
  if (evSum_.empty()) {
    int mh = 0; for (int i = 0; i < n; i++) mh = std::max(mh, H[i]);
    evSum_.assign(tree.size(), {});
    for (int l : leaves_) evSum_[size_t(l)].assign(size_t(mh), 0.f);
  }
  if (slip_.empty() && cfg.tremble > 0) for (int i = pathNode(0); i >= 0 && tree[i].kind == QKind::Action;) {
    const int nx = nextOnPath(i); if (nx < 0) break;
    const size_t h = size_t(H[tree[i].player]);
    slip_[i] = {std::vector<float>(h, 0.f), std::vector<float>(h * tree[i].nAct, 0.f)}; i = nx;
  }
  Rng rng(cfg.seed * 7919 + 13);
  const int R = int(runs_.size());
  std::vector<int> order(R);
  for (int i = 0; i < R; i++) order[i] = i;
  size_t pos = size_t(R);
  std::vector<int> runs;
  const int B = std::min(cfg.batch, R);
  for (int it = 0; it < cfg.iterations; it++) {
    iter_++;
    exact_ = float(it) >= float(cfg.iterations) * (1 - cfg.exact);
    float t = float(iter_);
    regDisc_ = (t - 1) / t;
    avgDisc_ = std::pow((t - 1) / t, 2.f);
    for (int p = 0; p < n; p++) {
      runs.clear();
      for (int k = 0; k < B; k++) {
        if (pos >= size_t(R)) { for (size_t i = size_t(R); i > 1; i--) std::swap(order[i - 1], order[rng.below(uint32_t(i))]); pos = 0; }
        runs.push_back(order[pos++]);
      }
      rootStrategies(false);
      pass(p, runs, true);
    }
  }
  solveSec += nowSeconds() - t0;
}

void Quick::evaluate(int p) {
  const double t0 = nowSeconds();
  if (values.size() != tree.size()) values.resize(tree.size());
  if (evSum_.empty()) { cfg.iterations = 0; solve(); }
  std::vector<int> all(cfg.evalRuns > 0 ? std::min(size_t(cfg.evalRuns), runs_.size()) : runs_.size());
  for (size_t i = 0; i < all.size(); i++) all[i] = int(i);
  rootStrategies(true);
  pass(p, all, false);
  evalSec += nowSeconds() - t0;
}

int Quick::nextOnPath(int i) const {
  if (tree[size_t(i)].kind != QKind::Action) return -1;
  int nx = -1; for (int a = 0; a < tree[size_t(i)].nAct; a++) if (tree[size_t(tree[size_t(i)].first + a)].onPath) nx = tree[size_t(i)].first + a;
  return nx;
}

// Für die Dauer der Rechnung besteht die Range des Spielers nur aus dieser einen Hand.
void Quick::evaluateHand(int p, int g) {
  const double t0 = nowSeconds();
  if (values.size() != tree.size()) values.resize(tree.size());
  if (evSum_.empty()) { cfg.iterations = 0; solve(); }
  rootStrategies(true);
  for (auto &v : values) { v.ev.clear(); v.sigma.clear(); v.mass.clear(); }
  int top = 0; while (top >= 0 && !(tree[size_t(top)].kind == QKind::Action && tree[size_t(top)].player == p)) top = nextOnPath(top);
  if (top < 0) { evalSec += nowSeconds() - t0; return; }
  below_.assign(tree.size(), 0); below_[size_t(top)] = 1;
  for (size_t i = size_t(top) + 1; i < tree.size(); i++) below_[i] = below_[size_t(tree[i].parent)];
  const int H0 = H[p], M0 = M[p], a1 = c1_[p][size_t(g)], a2 = c2_[p][size_t(g)];
  // Alles, was nach Händen des Spielers geordnet ist, beiseitelegen und durch eine Hand ersetzen
  auto one = [&](auto &v, auto fill) { auto old = std::move(v); v.assign(8, fill); if (!old.empty()) v[0] = old[size_t(g)]; return old; };
  auto c1 = one(c1_[p], uint8_t(0)), c2 = one(c2_[p], uint8_t(0)); auto wt = one(wt_[p], 0.f);
  std::vector<int16_t> same[QMAXP]; for (int j = 0; j < n; j++) if (j != p) same[j] = one(same_[p][j], int16_t(H[j]));
  std::vector<uint16_t> with[52]; for (int c = 0; c < 52; c++) with[c].swap(with_[p][c]);
  std::vector<std::vector<float>> sig(tree.size());
  for (size_t i = 0; i < tree.size(); i++) if (tree[i].kind == QKind::Action && tree[i].player == p) { sig[i].swap(sig_[i]); sig_[i].assign(size_t(tree[i].nAct) * 8, 0.f); for (int a = 0; a < tree[i].nAct; a++) sig_[i][size_t(a) * 8] = sig[i][size_t(a) * size_t(H0) + size_t(g)]; }
  struct Side { std::vector<uint16_t> idx, rank, with; std::vector<uint8_t> bucket; };
  std::vector<Side> side(runs_.size()); std::vector<int> runs;
  for (size_t k = 0; k < runs_.size(); k++) {
    Runout &r = runs_[k]; Side &s = side[k]; s.idx.swap(r.idx[p]); s.rank.swap(r.rank[p]); s.with.swap(r.with[p]); s.bucket = one(r.bucket[p], uint8_t(0));
    if (r.turn == a1 || r.turn == a2 || r.river == a1 || r.river == a2) continue; // diese Karten hält der Spieler
    for (size_t i = 0; i < s.idx.size(); i++) if (s.idx[i] == g) { r.idx[p] = {0}; r.rank[p] = {s.rank[i]}; break; }
    runs.push_back(int(k));
  }
  std::map<int, Side> turn;
  for (auto &[c, t] : turns_) { Side &s = turn[c]; s.with.swap(t.with[p]); s.bucket = one(t.bucket[p], uint8_t(0)); }
  H[p] = 8; M[p] = 1;
  pass(p, runs, false);
  H[p] = H0; M[p] = M0; rootEv[p].clear(); rootMass_[p].clear();
  c1_[p] = std::move(c1); c2_[p] = std::move(c2); wt_[p] = std::move(wt);
  for (int j = 0; j < n; j++) if (j != p) same_[p][j] = std::move(same[j]);
  for (int c = 0; c < 52; c++) with[c].swap(with_[p][c]);
  for (size_t k = 0; k < runs_.size(); k++) { Runout &r = runs_[k]; Side &s = side[k]; r.idx[p] = std::move(s.idx); r.rank[p] = std::move(s.rank); r.with[p] = std::move(s.with); r.bucket[p] = std::move(s.bucket); }
  for (auto &[c, t] : turns_) { Side &s = turn[c]; t.with[p] = std::move(s.with); t.bucket[p] = std::move(s.bucket); }
  for (size_t i = 0; i < tree.size(); i++) if (!sig[i].empty()) {
    sig_[i] = std::move(sig[i]); Values &V = values[i];
    if (!below_[i]) { V = {}; continue; }
    std::vector<float> ev(size_t(tree[i].nAct) * size_t(H0), 0.f), mass(size_t(H0), 0.f); mass[size_t(g)] = V.mass[0];
    for (int a = 0; a < tree[i].nAct; a++) ev[size_t(a) * size_t(H0) + size_t(g)] = V.ev[size_t(a) * 8];
    V.ev = std::move(ev); V.mass = std::move(mass); V.sigma = sig_[i];
  }
  below_.clear();
  evalSec += nowSeconds() - t0;
}

double Quick::averageValue(int p) const {
  double s = 0, m = 0;
  for (int h = 0; h < M[p]; h++) { double w = double(w_[p][h]) * rootMass_[p][h]; s += w * rootEv[p][h]; m += w; }
  return m > 0 ? s / m : 0;
}

// Equity einer einzelnen Hand gegen die Reichweiten der Gegner an einem Knoten
double Quick::handEquity(int p, int g, int node) const {
  const QNode &x = tree[node];
  double sum = 0; int cnt = 0;
  const int c = combo[p][g], c1 = COMBO.c1[c], c2 = COMBO.c2[c];
  for (const Runout &r : runs_) {
    if (r.turn == c1 || r.turn == c2 || r.river == c1 || r.river == c2) continue;
    int mine = -1;
    for (size_t k = 0; k < r.idx[p].size(); k++) if (r.idx[p][k] == g) { mine = r.rank[p][k]; break; }
    if (mine < 0) continue;
    double e = 1;
    for (int j = 0; j < n; j++) {
      if (j == p || !(x.active >> j & 1)) continue;
      const std::vector<float> &w = reach_[j][x.lane[j]];
      double a = 0, s = 0;
      for (size_t k = 0; k < r.idx[j].size(); k++) {
        const int h = r.idx[j][k];
        if (c1_[j][h] == c1 || c1_[j][h] == c2 || c2_[j][h] == c1 || c2_[j][h] == c2) continue;
        a += w[h]; if (r.rank[j][k] < mine) s += w[h]; else if (r.rank[j][k] == mine) s += 0.5 * w[h];
      }
      e *= a > 0 ? s / a : 0.5;
    }
    sum += e; cnt++;
  }
  return cnt ? sum / cnt * (popcount(x.active) > 2 ? share_[popcount(x.active)] : 1.f) : 0;
}

std::vector<float> Quick::reachAt(int player, int node) const { return reach_[player][tree[node].lane[player]]; }

int Quick::pathNode(size_t steps) const {
  int i = 0;
  for (size_t k = 0; k < steps; k++) {
    if (tree[i].kind != QKind::Action) return -1;
    int nx = -1;
    for (int a = 0; a < tree[i].nAct; a++) if (tree[tree[i].first + a].onPath) nx = tree[i].first + a;
    if (nx < 0) return -1;
    i = nx;
  }
  return i;
}

} // namespace ps
