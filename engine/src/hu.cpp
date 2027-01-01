#include "hu.hpp"
#include <istream>
#include <ostream>

namespace ps {

int suitPair(int a, int b) {
  if (a > b) std::swap(a, b);
  static const int t[4][4] = {{-1, 0, 1, 2}, {0, -1, 3, 4}, {1, 3, -1, 5}, {2, 4, 5, -1}};
  return t[a][b];
}
static int swapSuit(int card, int a, int b) {
  int s = suitOf(card);
  return mkCard(rankOf(card), s == a ? b : s == b ? a : s);
}

HuSolver::HuSolver(const HuConfig &c) : cfg(c) {
  if (cfg.board.size() < 3 || cfg.board.size() > 5) throw std::runtime_error("Das Board braucht 3 bis 5 Karten.");
  bt.build([&] { TreeConfig t = cfg.tree; t.startStreet = int(cfg.board.size()) - 3; return t; }());
  uint64_t bm = maskOf(cfg.board.data(), int(cfg.board.size()));
  for (int p = 0; p < 2; p++) {
    HandSet &h = hs[p];
    h.at.assign(NCOMBO, -1);
    for (int i = 0; i < NCOMBO; i++) {
      if (cfg.range[p].w[i] <= 0) continue;
      if ((cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i])) & bm) continue;
      h.at[i] = int16_t(h.m++);
      h.combo.push_back(uint16_t(i));
      h.c1.push_back(COMBO.c1[i]); h.c2.push_back(COMBO.c2[i]);
      h.w.push_back(cfg.range[p].w[i]);
      h.with[COMBO.c1[i]].push_back(uint16_t(h.m - 1));
      h.with[COMBO.c2[i]].push_back(uint16_t(h.m - 1));
    }
    if (!h.m) throw std::runtime_error(p == 0 ? "Die Range OOP ist auf diesem Board leer." : "Die Range IP ist auf diesem Board leer.");
    h.n = int(roundUp(h.m, 8));
    H[p] = h.n;
    h.combo.resize(h.n, 0xFFFF); h.c1.resize(h.n, 0); h.c2.resize(h.n, 0); h.w.resize(h.n, 0.f);
  }
  bool any = false;
  for (int p = 0; p < 2; p++) {
    hs[p].same.assign(H[p], int16_t(H[1 - p]));
    for (int i = 0; i < hs[p].m; i++) {
      int o = hs[1 - p].at[hs[p].combo[i]];
      if (o >= 0) hs[p].same[i] = int16_t(o);
    }
  }
  for (int i = 0; i < hs[0].m && !any; i++)
    for (int j = 0; j < hs[1].m && !any; j++)
      any = hs[0].c1[i] != hs[1].c1[j] && hs[0].c1[i] != hs[1].c2[j] && hs[0].c2[i] != hs[1].c1[j] && hs[0].c2[i] != hs[1].c2[j];
  if (!any) throw std::runtime_error("Die beiden Ranges passen auf diesem Board nicht zusammen.");
  buildBoards();
  bt.layout(H);
  size_t v = 0, s = 0;
  for (auto &T : bt.trees) {
    T.base = v; T.slotBase = s;
    v += T.stride * size_t(numBoards[T.street]);
    s += size_t(T.nAction) * numBoards[T.street];
    for (auto &x : T.n) if (x.kind == NodeKind::AllIn) (T.street == 0 ? needFlopM_ : needTurnM_) = true;
  }
  values_ = v; slots_ = s;
  memNeed_ = v * (cfg.compress ? 4 : 8) + s * 8;
  size_t pairs = size_t(H[0]) * H[1];
  if (needTurnM_) memNeed_ += pairs * numBoards[1];
  if (needFlopM_) memNeed_ += pairs * 2;
  memNeed_ += size_t(numBoards[2]) * (hs[0].m + hs[1].m) * 4;
  treeLocked_.assign(bt.trees.size(), 0);
}

HuSolver::Ctx &HuSolver::ctx(int i) {
  while (int(ctx_.size()) <= i) ctx_.push_back(std::make_unique<Ctx>());
  return *ctx_[i];
}

void HuSolver::buildBoards() {
  const int s0 = int(cfg.board.size()) - 3;
  // Farbtausch-Tabellen und Test, ob die Ranges ihn mitmachen
  bool ok[6];
  for (int a = 0; a < 4; a++)
    for (int b = a + 1; b < 4; b++) {
      int k = suitPair(a, b);
      ok[k] = cfg.useIso;
      for (int p = 0; p < 2; p++) {
        perm[p][k].assign(H[p], 0);
        for (int i = 0; i < H[p]; i++) perm[p][k][i] = int16_t(i);
        for (int i = 0; i < hs[p].m; i++) {
          int ci = hs[p].combo[i];
          int j = hs[p].at[comboIndex(swapSuit(COMBO.c1[ci], a, b), swapSuit(COMBO.c2[ci], a, b))];
          if (j < 0 || std::fabs(hs[p].w[j] - hs[p].w[i]) > 1e-6f) { ok[k] = false; j = i; }
          perm[p][k][i] = int16_t(j);
        }
      }
    }
  Board root;
  root.street = s0;
  root.cards = cfg.board;
  root.mask = maskOf(cfg.board.data(), int(cfg.board.size()));
  auto ranksIn = [](uint64_t m, int s) { return int((m >> (16 * s)) & 0x1FFF); };
  for (int s = 0; s < 4; s++) {
    root.suitClass[s] = uint8_t(s);
    for (int t = 0; t < s; t++)
      if (ok[suitPair(t, s)] && ranksIn(root.mask, t) == ranksIn(root.mask, s)) { root.suitClass[s] = root.suitClass[t]; break; }
  }
  boards.push_back(root);
  firstBoard[s0] = 0; numBoards[s0] = 1;
  for (int st = s0; st < 2; st++) {
    int from = firstBoard[st], to = from + numBoards[st];
    firstBoard[st + 1] = int(boards.size());
    for (int b = from; b < to; b++) {
      std::vector<ChanceChild> ch;
      for (int c = 0; c < 52; c++) {
        Board &B = boards[b];
        if (B.mask & cardBit(c)) continue;
        int s = suitOf(c);
        bool rep = true;
        for (int t = 0; t < s; t++) if (B.suitClass[t] == B.suitClass[s]) rep = false;
        if (!rep) continue;
        ChanceChild cc;
        cc.card = c;
        cc.members.push_back({c, -1});
        for (int t = s + 1; t < 4; t++)
          if (B.suitClass[t] == B.suitClass[s]) cc.members.push_back({mkCard(rankOf(c), t), suitPair(s, t)});
        Board nb;
        nb.street = st + 1;
        nb.cards = B.cards; nb.cards.push_back(c);
        nb.mask = B.mask | cardBit(c);
        nb.suitClass = B.suitClass;
        nb.suitClass[s] = uint8_t(10 + s); // diese Farbe steht jetzt für sich
        cc.board = int(boards.size());
        boards.push_back(nb);
        ch.push_back(std::move(cc));
      }
      boards[b].ch = std::move(ch);
    }
    numBoards[st + 1] = int(boards.size()) - firstBoard[st + 1];
  }
}

void HuSolver::buildSym() {
  std::map<std::array<uint8_t, 4>, int> seen;
  for (auto &B : boards) {
    if (B.street == 2) continue;
    std::array<uint8_t, 4> key{};
    bool any = false;
    for (int s = 0; s < 4; s++) {
      key[s] = uint8_t(s);
      for (int t = 0; t < s; t++) if (B.suitClass[t] == B.suitClass[s]) { key[s] = key[t]; any = true; break; }
    }
    if (!any) continue;
    auto it = seen.find(key);
    if (it != seen.end()) { B.sym = it->second; continue; }
    Sym S;
    for (int p = 0; p < 2; p++) {
      std::vector<int> id(hs[p].m, -1);
      std::vector<std::vector<uint16_t>> groups;
      for (int h = 0; h < hs[p].m; h++) {
        if (id[h] >= 0) continue;
        int g = int(groups.size());
        groups.push_back({uint16_t(h)});
        id[h] = g;
        for (size_t q = 0; q < groups[g].size(); q++)
          for (int a = 0; a < 4; a++)
            for (int b = a + 1; b < 4; b++)
              if (key[a] == key[b]) {
                int j = perm[p][suitPair(a, b)][groups[g][q]];
                if (id[j] < 0) { id[j] = g; groups[g].push_back(uint16_t(j)); }
              }
      }
      S.start[p].push_back(0);
      for (auto &g : groups) {
        if (g.size() < 2) continue;
        for (auto h : g) S.flat[p].push_back(h);
        S.start[p].push_back(uint32_t(S.flat[p].size()));
      }
    }
    B.sym = int(syms_.size());
    seen[key] = B.sym;
    syms_.push_back(std::move(S));
  }
}

void HuSolver::buildOrders() {
  std::map<uint64_t, int> seen;
  std::vector<uint64_t> masks;
  for (int b = firstBoard[2]; b < firstBoard[2] + numBoards[2]; b++) {
    auto [it, neu] = seen.insert({boards[b].mask, int(masks.size())});
    if (neu) masks.push_back(boards[b].mask);
    boards[b].order = it->second;
  }
  orders_.resize(masks.size());
  std::vector<std::pair<uint32_t, uint16_t>> v;
  std::vector<uint16_t> need;
  for (int i = 0; i < NCOMBO; i++) if (hs[0].at[i] >= 0 || hs[1].at[i] >= 0) need.push_back(uint16_t(i));
  for (size_t k = 0; k < masks.size(); k++) {
    v.clear();
    for (uint16_t i : need) {
      uint64_t hm = cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i]);
      if (hm & masks[k]) continue;
      v.push_back({evalMask(hm | masks[k]), i});
    }
    std::sort(v.begin(), v.end());
    Order &o = orders_[k];
    uint16_t rk = 0;
    for (size_t j = 0; j < v.size(); j++) {
      if (j && v[j].first != v[j - 1].first) rk++;
      for (int p = 0; p < 2; p++) {
        int h = hs[p].at[v[j].second];
        if (h >= 0) { o.idx[p].push_back(uint16_t(h)); o.rank[p].push_back(rk); }
      }
    }
  }
}

void HuSolver::clearConflicts8(int8_t *M) const {
  for (int i = 0; i < hs[0].m; i++) {
    int8_t *row = M + size_t(i) * H[1];
    for (int c : {int(hs[0].c1[i]), int(hs[0].c2[i])}) for (uint16_t j : hs[1].with[c]) row[j] = 0;
  }
}

// Summe über alle River-Karten von (Sieg - Niederlage) je Handpaar
void HuSolver::turnMatrix(int card, const std::vector<int> &cards, int8_t *M) const {
  uint64_t base = maskOf(cards.data(), int(cards.size()));
  if (card >= 0) base |= cardBit(card);
  std::vector<int16_t> ra(H[0]), rb(H[1]);
  std::vector<std::pair<uint32_t, uint16_t>> v;
  std::vector<int16_t> rk(NCOMBO);
  for (int r = 0; r < 52; r++) {
    if (base & cardBit(r)) continue;
    uint64_t bm = base | cardBit(r);
    v.clear();
    std::fill(rk.begin(), rk.end(), int16_t(-1));
    for (int i = 0; i < NCOMBO; i++) {
      if (hs[0].at[i] < 0 && hs[1].at[i] < 0) continue;
      uint64_t hm = cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i]);
      if (hm & bm) continue;
      v.push_back({evalMask(hm | bm), uint16_t(i)});
    }
    std::sort(v.begin(), v.end());
    int16_t k = 0;
    for (size_t j = 0; j < v.size(); j++) {
      if (j && v[j].first != v[j - 1].first) k++;
      rk[v[j].second] = k;
    }
    for (int i = 0; i < H[0]; i++) ra[i] = i < hs[0].m ? rk[hs[0].combo[i]] : int16_t(-1);
    for (int i = 0; i < H[1]; i++) rb[i] = i < hs[1].m ? rk[hs[1].combo[i]] : int16_t(-1);
    K->pairs8(M, ra.data(), H[0], rb.data(), H[1]);
  }
  clearConflicts8(M);
}

void HuSolver::buildAllin(Pool *pool) {
  const size_t N = size_t(H[0]) * H[1];
  const int s0 = boards[0].street;
  if (needTurnM_ && turnM_.empty()) {
    turnM_.resize(numBoards[1]);
    for (auto &m : turnM_) m.resize(N);
    auto job = [&](int i, int) { turnMatrix(-1, boards[firstBoard[1] + i].cards, turnM_[i].data()); };
    if (pool) pool->run(numBoards[1], job); else for (int i = 0; i < numBoards[1]; i++) job(i, 0);
  }
  if (needFlopM_ && s0 == 0 && flopM_.empty()) {
    flopM_.resize(N);
    std::vector<int> cs;
    for (int c = 0; c < 52; c++) if (!(boards[0].mask & cardBit(c))) cs.push_back(c);
    std::mutex mu;
    auto job = [&](int i, int) {
      Buffer<int8_t> M(N);
      turnMatrix(cs[i], cfg.board, M.data());
      std::lock_guard<std::mutex> l(mu);
      for (size_t k = 0; k < N; k++) flopM_[k] = int16_t(flopM_[k] + M[k]);
    };
    if (pool) pool->run(int(cs.size()), job); else for (int i = 0; i < int(cs.size()); i++) job(i, 0);
    for (size_t k = 0; k < N; k++) flopM_[k] = int16_t(flopM_[k] / 2); // jedes Paar (Turn, River) kam doppelt vor
  }
}

void HuSolver::allocate() {
  if (allocated()) return;
  buildSym();
  buildOrders();
  if (cfg.compress) { r16_.resize(values_); s16_.resize(values_); }
  else { r32_.resize(values_); s32_.resize(values_); }
  sR_.resize(std::max<size_t>(1, slots_));
  sS_.resize(std::max<size_t>(1, slots_));
}

void HuSolver::resetRegrets() {
  r16_.zero(); s16_.zero(); r32_.zero(); s32_.zero(); sR_.zero(); sS_.zero();
  iter_ = 0;
}

template <HuSolver::Mode M>
void HuSolver::strategyAt(int t, const TNode &x, int node, int b, float *sig) const {
  const StreetTree &T = bt.trees[t];
  const int A = x.nAct, h = H[x.player];
  const size_t o = offOf(T, x, b);
  if (M == CFR) {
    if (cfg.compress) K->match16(r16_.data() + o, A, h, sig); else K->match32(r32_.data() + o, A, h, sig);
  } else {
    if (cfg.compress) K->norm16(s16_.data() + o, A, h, sig); else K->norm32(s32_.data() + o, A, h, sig);
  }
  if (treeLocked_[t]) {
    auto it = locks_.find(lockKey(t, node, b));
    if (it != locks_.end()) {
      const auto &L = it->second;
      for (int i = 0; i < h; i++) if (L.mask[i]) for (int a = 0; a < A; a++) sig[a * h + i] = L.sig[a * h + i];
    }
  }
}

void HuSolver::averageStrategy(int t, int node, int b, float *sig) const {
  strategyAt<EV>(t, bt.trees[t].n[node], node, b, sig);
}

// Auszahlung an p: lose = Betrag bei Niederlage, half = halber Abstand Sieg - Niederlage
void HuSolver::terminalPay(const TNode &x, int p, float &lose, float &half) const {
  const float P = cfg.tree.pot;
  float pot = P + x.put[0] + x.put[1];
  float win = pot - bt.rakeOf(pot) - x.put[p];
  lose = -x.put[p];
  half = 0.5f * (win - lose);
}

template <HuSolver::Mode M>
void HuSolver::street(int t, int b, int p, const float *reach, float *out, Ctx &c, Pool *pool, StreetView *view) {
  const StreetTree &T = bt.trees[t];
  const int o = 1 - p, Hp = H[p], Ho = H[o], N = int(T.n.size());
  const Board &B = boards[b];
  ArenaScope scope(c.arena);
  Arena &ar = c.arena;

  // 1. Vorwärts: Reichweiten des Gegners
  float **lane = reinterpret_cast<float **>(ar.alloc(size_t(T.nLanes[p]) * 2));
  float *const root = ar.alloc(Ho);
  std::memcpy(root, reach, sizeof(float) * Ho);
  lane[0] = root;
  float *sigBuf = nullptr;
  size_t sigCap = 0;
  for (int i = 0; i < N; i++) {
    const TNode &x = T.n[i];
    if (x.kind != NodeKind::Action || x.player == p) continue;
    size_t need = size_t(x.nAct) * Ho;
    if (need > sigCap) { sigBuf = ar.alloc(need); sigCap = need; }
    strategyAt<M>(t, x, i, b, sigBuf);
    for (int a = 0; a < x.nAct; a++) {
      const TNode &k = T.n[x.first + a];
      float *q = ar.alloc(Ho);
      K->mul(lane[x.lane[p]], sigBuf + size_t(a) * Ho, q, Ho);
      lane[k.lane[p]] = q;
    }
  }

  // 2. Blätter
  float **cfv = reinterpret_cast<float **>(ar.alloc(size_t(N) * 2));
  for (int i = 0; i < N; i++) cfv[i] = nullptr;
  float **All = reinterpret_cast<float **>(ar.alloc(size_t(T.nLanes[p]) * 2));
  float **S = reinterpret_cast<float **>(ar.alloc(size_t(T.nLanes[p]) * 2));
  const auto &fl = T.foldLanes[p];
  {
    float *work = ar.alloc((size_t(Ho) + 8 + 2 * size_t(Hp)) * 8);
    const float *in[LANES]; float *sOut[LANES], *aOut[LANES];
    for (size_t k = 0; k < fl.size(); k += LANES) {
      int n = int(std::min<size_t>(LANES, fl.size() - k));
      for (int j = 0; j < n; j++) {
        in[j] = lane[fl[k + j]];
        aOut[j] = All[fl[k + j]] = ar.alloc(Hp);
        sOut[j] = S[fl[k + j]] = T.street == 2 ? ar.alloc(Hp) : nullptr;
      }
      if (T.street == 2) {
        const Order &od = orders_[B.order];
        SideOrder oo{od.idx[o].data(), od.rank[o].data(), int(od.idx[o].size())};
        SideOrder po{od.idx[p].data(), od.rank[p].data(), int(od.idx[p].size())};
        K->showdown(in, n, oo, hs[o].cards(), po, hs[p].cards(), hs[p].same.data(), sOut, aOut, work);
      } else {
        K->blockers(in, n, hs[o].cards(), hs[p].cards(), hs[p].same.data(), aOut, work);
      }
    }
  }
  struct Job { int node, child; float *v; };
  std::vector<Job> jobs;
  for (int i = 0; i < N; i++) {
    const TNode &x = T.n[i];
    switch (x.kind) {
    case NodeKind::Action: break;
    case NodeKind::Fold: {
      cfv[i] = ar.alloc(Hp);
      float amt;
      if (x.player == p) amt = -x.put[p];
      else {
        // Der ungedeckte Teil des letzten Einsatzes geht zurück und zählt nicht zum Pot.
        float pot = cfg.tree.pot + 2 * x.put[o];
        amt = cfg.tree.pot + x.put[o] - bt.rakeOf(pot);
      }
      const float *A = All[x.lane[p]];
      K->lin2(cfv[i], A, amt, A, 0, Hp);
      break;
    }
    case NodeKind::Showdown: {
      cfv[i] = ar.alloc(Hp);
      float lose, half; terminalPay(x, p, lose, half);
      K->lin2(cfv[i], All[x.lane[p]], lose, S[x.lane[p]], half, Hp);
      break;
    }
    case NodeKind::AllIn: {
      cfv[i] = ar.alloc(Hp);
      float lose, half; terminalPay(x, p, lose, half);
      float *d = ar.alloc(Hp);
      const float *r = lane[x.lane[p]];
      float div;
      if (T.street == 1) {
        const int8_t *Mx = turnM_[b - firstBoard[1]].data();
        if (p == 0) K->matvec8(Mx, H[0], H[1], r, d); else K->matvec8t(Mx, H[0], H[1], r, d);
        div = 1.f / 44;
      } else {
        const int16_t *Mx = flopM_.data();
        if (p == 0) K->matvec16(Mx, H[0], H[1], r, d); else K->matvec16t(Mx, H[0], H[1], r, d);
        div = 1.f / 990;
      }
      K->lin2(cfv[i], All[x.lane[p]], lose + half, d, half * div, Hp);
      break;
    }
    case NodeKind::Chance: {
      cfv[i] = ar.alloc(Hp);
      std::memset(cfv[i], 0, sizeof(float) * Hp);
      const float inv = 1.f / float(52 - int(B.cards.size()) - 4);
      const float *r = lane[x.lane[p]];
      auto one = [&](const ChanceChild &cc, float *v, Ctx &cx) {
        ArenaScope s2(cx.arena);
        float *q = cx.arena.alloc(Ho);
        std::memcpy(q, r, sizeof(float) * Ho);
        for (uint16_t h : hs[o].with[cc.card]) q[h] = 0;
        // Kommt der Gegner nie hierher, sind alle Werte 0.
        if (M != EV && !K->anyPos(q, Ho)) { std::memset(v, 0, sizeof(float) * Hp); return; }
        street<M>(x.next, cc.board, p, q, v, cx, nullptr, nullptr);
        for (uint16_t h : hs[p].with[cc.card]) v[h] = 0;
      };
      auto collect = [&](const ChanceChild &cc, const float *v) {
        for (auto &m : cc.members) {
          if (m.second < 0) K->axpy(cfv[i], v, inv, Hp);
          else {
            const int16_t *pm = perm[p][m.second].data();
            float *d = cfv[i];
            for (int h = 0; h < Hp; h++) d[h] += inv * v[pm[h]];
          }
        }
      };
      if (pool) {
        for (size_t k = 0; k < B.ch.size(); k++) jobs.push_back({i, int(k), ar.alloc(Hp)});
      } else {
        float *v = ar.alloc(Hp);
        for (auto &cc : B.ch) {
          one(cc, v, c);
          collect(cc, v);
          if (view) view->childCfv[p][i].emplace_back(v, v + Hp);
        }
      }
      break;
    }
    }
  }
  if (!jobs.empty()) {
    // Alle Karten aller Zweige in einem Rutsch verteilen, große Teilbäume zuerst
    std::vector<int> ord(jobs.size());
    for (size_t k = 0; k < ord.size(); k++) ord[k] = int(k);
    std::stable_sort(ord.begin(), ord.end(), [&](int a, int bb) {
      return bt.trees[T.n[jobs[a].node].next].stride > bt.trees[T.n[jobs[bb].node].next].stride;
    });
    for (int w = 0; w < pool->size(); w++) ctx(w);
    pool->run(int(jobs.size()), [&](int q, int w) {
      const Job &J = jobs[ord[q]];
      const TNode &x = T.n[J.node];
      const ChanceChild &cc = B.ch[J.child];
      Ctx &cx = w == 0 ? c : *ctx_[w];
      ArenaScope s2(cx.arena);
      float *qv = cx.arena.alloc(Ho);
      std::memcpy(qv, lane[x.lane[p]], sizeof(float) * Ho);
      for (uint16_t h : hs[o].with[cc.card]) qv[h] = 0;
      if (M != EV && !K->anyPos(qv, Ho)) { std::memset(J.v, 0, sizeof(float) * Hp); return; }
      street<M>(x.next, cc.board, p, qv, J.v, cx, nullptr, nullptr);
      for (uint16_t h : hs[p].with[cc.card]) J.v[h] = 0;
    });
    const float inv = 1.f / float(52 - int(B.cards.size()) - 4);
    for (auto &J : jobs) {
      float *d = cfv[J.node];
      for (auto &m : B.ch[J.child].members) {
        if (m.second < 0) K->axpy(d, J.v, inv, Hp);
        else {
          const int16_t *pm = perm[p][m.second].data();
          for (int h = 0; h < Hp; h++) d[h] += inv * J.v[pm[h]];
        }
      }
      if (view) view->childCfv[p][J.node].emplace_back(J.v, J.v + Hp);
    }
  }

  // Farbsymmetrie bitgenau halten, sonst laufen gleichwertige Hände mit der Zeit auseinander
  if (B.sym >= 0) {
    const Sym &Y = syms_[B.sym];
    const auto &st = Y.start[p]; const auto &f = Y.flat[p];
    for (int i = 0; i < N; i++) {
      if (T.n[i].kind == NodeKind::Action) continue;
      float *v = cfv[i];
      for (size_t g = 0; g + 1 < st.size(); g++) {
        float s = 0;
        for (uint32_t k = st[g]; k < st[g + 1]; k++) s += v[f[k]];
        s /= float(st[g + 1] - st[g]);
        for (uint32_t k = st[g]; k < st[g + 1]; k++) v[f[k]] = s;
      }
    }
  }

  // 3. Rückwärts: Werte zusammenfassen, eigene Regrets fortschreiben.
  // Ohne Ansicht wird der Speicher des ersten Kindes weiterverwendet.
  for (int i = N - 1; i >= 0; i--) {
    const TNode &x = T.n[i];
    if (x.kind != NodeKind::Action) continue;
    const int A = x.nAct;
    const float *kids[64];
    for (int a = 0; a < A; a++) kids[a] = cfv[x.first + a];
    float *v = view ? ar.alloc(Hp) : cfv[x.first];
    if (x.player != p) {
      if (v != kids[0]) std::memcpy(v, kids[0], sizeof(float) * Hp);
      for (int a = 1; a < A; a++) K->add(v, kids[a], Hp);
    } else {
      ArenaScope s2(ar);
      float *sig = ar.alloc(size_t(A) * Hp), *tv = ar.alloc(Hp);
      const LockData *L = nullptr;
      if (treeLocked_[t]) {
        auto it = locks_.find(lockKey(t, i, b));
        if (it != locks_.end()) L = &it->second;
      }
      if (M == BR) {
        K->maxOf(kids, tv, A, Hp);
        if (L) for (int h = 0; h < Hp; h++) if (L->mask[h]) {
          float s = 0; for (int a = 0; a < A; a++) s += L->sig[size_t(a) * Hp + h] * kids[a][h];
          tv[h] = s;
        }
      } else {
        strategyAt<M>(t, x, i, b, sig);
        if (M == EV) K->mix(sig, kids, tv, A, Hp);
        else {
          const size_t of = offOf(T, x, b), sl = slotOf(T, x, b);
          if (cfg.compress)
            K->update16(r16_.data() + of, &sR_[sl], s16_.data() + of, &sS_[sl], sig, kids, tv, ar.alloc(size_t(A) * Hp),
                        A, Hp, disc_.alpha, disc_.beta, disc_.gamma, nullptr);
          else
            K->update32(r32_.data() + of, s32_.data() + of, sig, kids, tv, A, Hp, disc_.alpha, disc_.beta, disc_.gamma, nullptr);
        }
      }
      std::memcpy(v, tv, sizeof(float) * Hp);
    }
    cfv[i] = v;
  }
  std::memcpy(out, cfv[0], sizeof(float) * Hp);

  if (view) {
    float *work = ar.alloc((size_t(Ho) + 8 + size_t(Hp)) * 8);
    for (int i = 0; i < N; i++) {
      view->cfv[p][i].assign(cfv[i], cfv[i] + Hp);
      const float *l = lane[T.n[i].lane[p]];
      view->reach[o][i].assign(l, l + Ho);
      view->mass[p][i].assign(Hp, 0.f);
      float *dst = view->mass[p][i].data();
      K->blockers(&l, 1, hs[o].cards(), hs[p].cards(), hs[p].same.data(), &dst, work);
      for (int cd : B.cards) for (uint16_t h : hs[p].with[cd]) dst[h] = 0;
    }
  }
}

void HuSolver::iterate(Pool &pool) {
  allocate();
  if (sR_.empty()) { // aus einer Datei geladen: Regrets fehlen, die Rechnung beginnt neu
    if (cfg.compress) r16_.resize(values_); else r32_.resize(values_);
    sR_.resize(std::max<size_t>(1, slots_));
    iter_ = 0;
  }
  if ((needTurnM_ && turnM_.empty()) || (needFlopM_ && flopM_.empty())) buildAllin(&pool);
  // Discounted CFR. Die Strategiesumme beginnt bei Zweierpotenzen von 4 neu,
  // damit frühe, schlechte Strategien nicht im Mittel hängen bleiben.
  int t = iter_;
  int p4 = 0;
  for (int q = 1; q <= t; q *= 4) p4 = q;
  double ta = std::max(0, t - 1), tg = t - p4;
  double pa = ta * std::sqrt(ta);
  disc_.alpha = float(pa / (pa + 1));
  disc_.beta = 0.5f;
  disc_.gamma = float(std::pow(tg / (tg + 1), 3));
  std::vector<float> out(std::max(H[0], H[1]));
  for (int p = 0; p < 2; p++) street<CFR>(0, 0, p, hs[1 - p].w.data(), out.data(), ctx(0), pool.size() > 1 ? &pool : nullptr, nullptr);
  iter_++;
}

double HuSolver::exploitability(Pool &pool) {
  allocate();
  if ((needTurnM_ && turnM_.empty()) || (needFlopM_ && flopM_.empty())) buildAllin(&pool);
  double gain = 0;
  Pool *pp = pool.size() > 1 ? &pool : nullptr;
  for (int p = 0; p < 2; p++) {
    std::vector<float> br(H[p]), ev(H[p]);
    street<BR>(0, 0, p, hs[1 - p].w.data(), br.data(), ctx(0), pp, nullptr);
    street<EV>(0, 0, p, hs[1 - p].w.data(), ev.data(), ctx(0), pp, nullptr);
    double g = 0;
    for (int h = 0; h < hs[p].m; h++) g += double(hs[p].w[h]) * (br[h] - ev[h]);
    gain += g;
  }
  double mass = 0;
  for (int i = 0; i < hs[0].m; i++) {
    double s = 0;
    for (int j = 0; j < hs[1].m; j++)
      if (hs[0].c1[i] != hs[1].c1[j] && hs[0].c1[i] != hs[1].c2[j] && hs[0].c2[i] != hs[1].c1[j] && hs[0].c2[i] != hs[1].c2[j]) s += hs[1].w[j];
    mass += s * hs[0].w[i];
  }
  return gain / mass / 2;
}

void HuSolver::viewStreet(int tree, int board, const float *r0, const float *r1, Pool &pool, StreetView &v, bool wantChildren) {
  allocate();
  if ((needTurnM_ && turnM_.empty()) || (needFlopM_ && flopM_.empty())) buildAllin(&pool);
  const auto &T = bt.trees[tree];
  const int N = int(T.n.size());
  v.tree = tree; v.board = board;
  for (int p = 0; p < 2; p++) {
    v.reach[p].assign(N, {}); v.cfv[p].assign(N, {}); v.mass[p].assign(N, {}); v.childCfv[p].clear();
  }
  v.sigma.assign(N, {});
  const float *r[2] = {r0, r1};
  std::vector<float> out(std::max(H[0], H[1]));
  for (int p = 0; p < 2; p++) street<EV>(tree, board, p, r[1 - p], out.data(), ctx(0), pool.size() > 1 ? &pool : nullptr, &v);
  for (int i = 0; i < N; i++)
    if (T.n[i].kind == NodeKind::Action) {
      v.sigma[i].resize(size_t(T.n[i].nAct) * H[T.n[i].player]);
      averageStrategy(tree, i, board, v.sigma[i].data());
    }
  if (!wantChildren) for (int p = 0; p < 2; p++) v.childCfv[p].clear();
}

void HuSolver::equity(int board, int p, const float *oppReach, float *eq, float *mass) {
  allocate();
  const Board &B = boards[board];
  const int o = 1 - p, Hp = H[p], Ho = H[o];
  std::vector<float> d(Hp), a(Hp);
  Buffer<float> work((size_t(Ho) + 8 + 2 * size_t(Hp)) * 8);
  float *aO = a.data(), *dO = d.data();
  std::vector<float> r(oppReach, oppReach + Ho);
  for (int c : B.cards) for (uint16_t h : hs[o].with[c]) r[h] = 0;
  const float *in = r.data();
  if (B.street == 2) {
    const Order &od = orders_[B.order];
    SideOrder oo{od.idx[o].data(), od.rank[o].data(), int(od.idx[o].size())};
    SideOrder po{od.idx[p].data(), od.rank[p].data(), int(od.idx[p].size())};
    K->showdown(&in, 1, oo, hs[o].cards(), po, hs[p].cards(), hs[p].same.data(), &dO, &aO, work.data());
    for (int h = 0; h < Hp; h++) { mass[h] = a[h]; eq[h] = a[h] > 1e-12f ? 0.5f * d[h] / a[h] : 0; }
    return;
  }
  K->blockers(&in, 1, hs[o].cards(), hs[p].cards(), hs[p].same.data(), &aO, work.data());
  float div;
  if (B.street == 1) {
    const size_t N = size_t(H[0]) * H[1];
    int8_t *M;
    Buffer<int8_t> tmp;
    if (!turnM_.empty()) M = turnM_[board - firstBoard[1]].data();
    else { tmp.resize(N); turnMatrix(-1, B.cards, tmp.data()); M = tmp.data(); }
    if (p == 0) K->matvec8(M, H[0], H[1], r.data(), d.data()); else K->matvec8t(M, H[0], H[1], r.data(), d.data());
    div = 1.f / 44;
  } else {
    if (flopM_.empty()) { needFlopM_ = true; buildAllin(nullptr); }
    if (p == 0) K->matvec16(flopM_.data(), H[0], H[1], r.data(), d.data()); else K->matvec16t(flopM_.data(), H[0], H[1], r.data(), d.data());
    div = 1.f / 990;
  }
  for (int c : B.cards) for (uint16_t h : hs[p].with[c]) a[h] = 0;
  for (int h = 0; h < Hp; h++) { mass[h] = a[h]; eq[h] = a[h] > 1e-12f ? 0.5f + 0.5f * d[h] * div / a[h] : 0; }
}

void HuSolver::lock(int t, int node, int b, const float *sigma, const uint8_t *mask) {
  const TNode &x = bt.trees[t].n[node];
  const int h = H[x.player];
  LockData L;
  L.sig.assign(sigma, sigma + size_t(x.nAct) * h);
  if (mask) L.mask.assign(mask, mask + h); else L.mask.assign(h, 1);
  // Gleichwertige Farben bekommen dieselbe Sperre, sonst passt die Farbsymmetrie nicht mehr
  if (boards[b].sym >= 0) {
    const Sym &Y = syms_[boards[b].sym];
    const auto &st = Y.start[x.player]; const auto &f = Y.flat[x.player];
    for (size_t g = 0; g + 1 < st.size(); g++) {
      int cnt = 0; for (uint32_t k = st[g]; k < st[g + 1]; k++) cnt += L.mask[f[k]] != 0;
      if (!cnt) continue;
      for (int a = 0; a < x.nAct; a++) {
        float s = 0; for (uint32_t k = st[g]; k < st[g + 1]; k++) if (L.mask[f[k]]) s += L.sig[size_t(a) * h + f[k]];
        for (uint32_t k = st[g]; k < st[g + 1]; k++) L.sig[size_t(a) * h + f[k]] = s / float(cnt);
      }
      for (uint32_t k = st[g]; k < st[g + 1]; k++) L.mask[f[k]] = 1;
    }
  }
  locks_[lockKey(t, node, b)] = std::move(L);
  treeLocked_[t] = 1;
}
void HuSolver::unlock(int t, int node, int b) {
  locks_.erase(lockKey(t, node, b));
  treeLocked_[t] = 0;
  for (auto &k : locks_) if (int(k.first >> 40) == t) treeLocked_[t] = 1;
}
bool HuSolver::isLocked(int t, int node, int b) const { return locks_.count(lockKey(t, node, b)) > 0; }

// ---- Datei: je Knoten A-1 Zeilen in 8 Bit, Folgen von 0 und 255 gekürzt ------
bool HuSolver::save(std::ostream &out, const std::function<void(double)> &progress) const {
  if (!allocated()) return false;
  uint64_t head[2] = {values_, slots_};
  out.write(reinterpret_cast<const char *>(head), sizeof head);
  std::string buf; std::vector<float> sig; std::vector<uint8_t> v;
  size_t done = 0;
  for (size_t t = 0; t < bt.trees.size(); t++) {
    const StreetTree &T = bt.trees[t];
    for (int b = firstBoard[T.street]; b < firstBoard[T.street] + numBoards[T.street]; b++)
      for (size_t i = 0; i < T.n.size(); i++) {
        const TNode &x = T.n[i];
        if (x.kind != NodeKind::Action) continue;
        const int h = H[x.player], m = hs[x.player].m;
        sig.resize(size_t(x.nAct) * h);
        strategyAt<EV>(int(t), x, int(i), b, sig.data());
        v.clear();
        for (int a = 0; a + 1 < x.nAct; a++) for (int k = 0; k < m; k++) v.push_back(uint8_t(std::lround(std::clamp(sig[size_t(a) * h + k], 0.f, 1.f) * 255)));
        for (size_t k = 0; k < v.size();) {
          if (v[k] != 0 && v[k] != 255) { buf += char(v[k++]); continue; }
          size_t n = 1; while (n < 255 && k + n < v.size() && v[k + n] == v[k]) n++;
          buf += char(v[k]); buf += char(uint8_t(n)); k += n;
        }
        done += size_t(x.nAct) * h;
        if (buf.size() > (1u << 20)) { out.write(buf.data(), std::streamsize(buf.size())); buf.clear(); if (!out) return false; if (progress) progress(double(done) / double(values_)); }
      }
  }
  out.write(buf.data(), std::streamsize(buf.size()));
  return bool(out);
}

bool HuSolver::load(std::istream &in) {
  uint64_t head[2] = {};
  in.read(reinterpret_cast<char *>(head), sizeof head);
  if (!in || head[0] != values_ || head[1] != slots_) return false;
  buildSym(); buildOrders();
  if (cfg.compress) s16_.resize(values_); else s32_.resize(values_);
  sS_.resize(std::max<size_t>(1, slots_));
  std::string buf(1 << 20, 0); size_t at = 0, len = 0;
  auto next = [&]() -> int {
    if (at == len) { in.read(buf.data(), std::streamsize(buf.size())); len = size_t(in.gcount()); at = 0; if (!len) return -1; }
    return uint8_t(buf[at++]);
  };
  int run = 0, value = 0;
  for (size_t t = 0; t < bt.trees.size(); t++) {
    const StreetTree &T = bt.trees[t];
    for (int b = firstBoard[T.street]; b < firstBoard[T.street] + numBoards[T.street]; b++)
      for (const TNode &x : T.n) {
        if (x.kind != NodeKind::Action) continue;
        const int h = H[x.player], m = hs[x.player].m; const size_t o = offOf(T, x, b);
        sS_[slotOf(T, x, b)] = 1;
        std::vector<int> left(m, 255);
        for (int a = 0; a < x.nAct; a++) for (int k = 0; k < m; k++) {
          int q = left[k];
          if (a + 1 < x.nAct) {
            if (run > 0) { q = value; run--; }
            else { q = next(); if (q < 0) return false; if (q == 0 || q == 255) { value = q; run = next(); if (run < 1) return false; run--; } }
            left[k] = std::max(0, left[k] - q);
          }
          if (cfg.compress) s16_[o + size_t(a) * h + k] = uint16_t(q * 257); else s32_[o + size_t(a) * h + k] = float(q) / 255;
        }
        if (run) return false;
      }
  }
  return true;
}

} // namespace ps
