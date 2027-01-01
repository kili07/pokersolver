#include "equity.hpp"
#include "kernels.hpp"

namespace ps {

static const uint16_t CLASS_EQ[] = {
#include "preflop_eq.inc"
};

// Bis auf Farbtausch verschiedene Boards mit Vielfachheit
static std::vector<std::pair<uint64_t, float>> isoBoards() {
  std::vector<std::pair<uint64_t, float>> out;
  out.reserve(140000);
  for (int a = 0; a < 48; a++) for (int b = a + 1; b < 49; b++) for (int c = b + 1; c < 50; c++)
    for (int d = c + 1; d < 51; d++) for (int e = d + 1; e < 52; e++) {
      uint64_t m = cardBit(a) | cardBit(b) | cardBit(c) | cardBit(d) | cardBit(e);
      uint32_t s0 = m & 0xFFFF, s1 = (m >> 16) & 0xFFFF, s2 = (m >> 32) & 0xFFFF, s3 = uint32_t(m >> 48);
      if (s0 < s1 || s1 < s2 || s2 < s3) continue;
      int run = 1; float mult = 24;
      uint32_t v[4] = {s0, s1, s2, s3};
      for (int i = 1; i <= 4; i++) {
        if (i < 4 && v[i] == v[i - 1]) run++;
        else { mult /= run == 1 ? 1.f : run == 2 ? 2.f : run == 3 ? 6.f : 24.f; run = 1; }
      }
      out.push_back({m, mult});
    }
  return out;
}

struct Sorter { // alle Hände einer Liste auf einem Board nach Stärke
  std::vector<std::pair<uint32_t, uint16_t>> v;
  std::vector<uint16_t> idx, rank;
  void run(const std::vector<uint16_t> &combos, uint64_t board) {
    v.clear();
    for (size_t h = 0; h < combos.size(); h++) {
      uint64_t m = cardBit(COMBO.c1[combos[h]]) | cardBit(COMBO.c2[combos[h]]);
      if (m & board) continue;
      v.push_back({evalMask(m | board), uint16_t(h)});
    }
    std::sort(v.begin(), v.end());
    idx.resize(v.size()); rank.resize(v.size());
  }
  // Rang so, dass zwei Listen vergleichbar bleiben: laufende Nummer der Werte
  void number(const std::vector<uint32_t> &vals) {
    size_t k = 0;
    for (size_t i = 0; i < v.size(); i++) {
      while (vals[k] < v[i].first) k++;
      idx[i] = v[i].second; rank[i] = uint16_t(k);
    }
  }
};

void computeClassEquity(Pool &pool, std::vector<double> &eq) {
  auto boards = isoBoards();
  std::vector<uint16_t> all(NCOMBO);
  for (int i = 0; i < NCOMBO; i++) all[i] = uint16_t(i);
  const int H = int(roundUp(NCOMBO, 8));
  std::vector<uint8_t> c1(H, 0), c2(H, 0);
  std::vector<int16_t> same(H, int16_t(H));
  for (int i = 0; i < NCOMBO; i++) { c1[i] = COMBO.c1[i]; c2[i] = COMBO.c2[i]; same[i] = int16_t(i); }
  std::vector<std::vector<float>> ind(NCLASS, std::vector<float>(H, 0.f));
  for (int i = 0; i < NCOMBO; i++) ind[COMBO.cls[i]][i] = 1;
  std::vector<std::vector<double>> acc(pool.size(), std::vector<double>(NCLASS * NCLASS, 0.0));
  std::vector<std::vector<double>> mass = acc;
  const int CH = 256;
  pool.run(int((boards.size() + CH - 1) / CH), [&](int ci, int w) {
    static thread_local Sorter so;
    static thread_local Buffer<float> buf;
    if (buf.empty()) buf.resize(size_t(H) * (16 + 8 * 4) + 1024);
    float *S[8], *A[8];
    for (int l = 0; l < 8; l++) { S[l] = buf.data() + size_t(l) * H; A[l] = buf.data() + size_t(8 + l) * H; }
    float *work = buf.data() + size_t(16) * H;
    for (size_t b = size_t(ci) * CH; b < std::min(boards.size(), size_t(ci + 1) * CH); b++) {
      so.run(all, boards[b].first);
      uint16_t rk = 0;
      for (size_t i = 0; i < so.v.size(); i++) { if (i && so.v[i].first != so.v[i - 1].first) rk++; so.idx[i] = so.v[i].second; so.rank[i] = rk; }
      SideOrder o{so.idx.data(), so.rank.data(), int(so.idx.size())};
      SideCards sc{c1.data(), c2.data(), H, NCOMBO};
      for (int k = 0; k < NCLASS; k += 8) {
        int m = std::min(8, NCLASS - k);
        const float *in[8]; for (int l = 0; l < m; l++) in[l] = ind[k + l].data();
        K->showdown(in, m, o, sc, o, sc, same.data(), S, A, work);
        for (int l = 0; l < m; l++) {
          float t[NCLASS] = {}, a[NCLASS] = {};
          for (uint16_t h : so.idx) { t[COMBO.cls[h]] += S[l][h]; a[COMBO.cls[h]] += A[l][h]; }
          double *T = acc[w].data(), *M = mass[w].data();
          for (int i = 0; i < NCLASS; i++) { T[i * NCLASS + k + l] += double(t[i]) * boards[b].second; M[i * NCLASS + k + l] += double(a[i]) * boards[b].second; }
        }
      }
    }
  });
  eq.assign(NCLASS * NCLASS, 0);
  for (int i = 0; i < NCLASS * NCLASS; i++) {
    double s = 0, m = 0;
    for (int w = 0; w < pool.size(); w++) { s += acc[w][i]; m += mass[w][i]; }
    eq[i] = m > 0 ? 0.5 * s / m : 0.5;
  }
}

float classEquity(int a, int b) {
  if constexpr (sizeof(CLASS_EQ) / 2 >= NCLASS * NCLASS) return float(CLASS_EQ[size_t(a) * NCLASS + b]) * (1.f / 60000);
  return 0.5f;
}

float classPairs(int a, int b) {
  static const std::vector<float> t = [] {
    std::vector<float> v(NCLASS * NCLASS, 0.f);
    for (int i = 0; i < NCOMBO; i++)
      for (int j = 0; j < NCOMBO; j++) {
        if (COMBO.c1[i] == COMBO.c1[j] || COMBO.c1[i] == COMBO.c2[j] || COMBO.c2[i] == COMBO.c1[j] || COMBO.c2[i] == COMBO.c2[j]) continue;
        v[size_t(COMBO.cls[i]) * NCLASS + COMBO.cls[j]] += 1.f / COMBO.clsCount[COMBO.cls[i]];
      }
    return v;
  }();
  return t[size_t(a) * NCLASS + b];
}

static bool suitSymmetric(const Range &r) {
  float lo[NCLASS], hi[NCLASS];
  std::fill(lo, lo + NCLASS, 9.f); std::fill(hi, hi + NCLASS, -1.f);
  for (int i = 0; i < NCOMBO; i++) { int c = COMBO.cls[i]; lo[c] = std::min(lo[c], r.w[i]); hi[c] = std::max(hi[c], r.w[i]); }
  for (int c = 0; c < NCLASS; c++) if (hi[c] - lo[c] > 1e-6f) return false;
  return true;
}

static EquityResult twoRanges(const std::vector<Range> &r, const std::vector<int> &board, uint64_t gone, Pool &pool, uint64_t seed) {
  EquityResult R;
  R.side.resize(2);
  std::vector<uint16_t> list[2];
  std::vector<uint8_t> c1[2], c2[2];
  std::vector<float> w[2];
  std::vector<int16_t> same[2];
  std::vector<int> at[2];
  int H[2], M[2];
  for (int p = 0; p < 2; p++) {
    at[p].assign(NCOMBO, -1);
    for (int i = 0; i < NCOMBO; i++) {
      if (r[p].w[i] <= 0 || ((cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i])) & gone)) continue;
      at[p][i] = int(list[p].size());
      list[p].push_back(uint16_t(i)); c1[p].push_back(COMBO.c1[i]); c2[p].push_back(COMBO.c2[i]); w[p].push_back(r[p].w[i]);
    }
    M[p] = int(list[p].size()); H[p] = int(roundUp(size_t(std::max(1, M[p])), 8));
    if (!M[p]) throw std::runtime_error("Eine Range ist leer (oder alle Hände sind durch bekannte Karten blockiert)");
    c1[p].resize(H[p], 0); c2[p].resize(H[p], 0); w[p].resize(H[p], 0.f);
  }
  for (int p = 0; p < 2; p++) {
    same[p].assign(H[p], int16_t(H[1 - p]));
    for (int h = 0; h < M[p]; h++) if (at[1 - p][list[p][h]] >= 0) same[p][h] = int16_t(at[1 - p][list[p][h]]);
  }
  // Boards zusammenstellen
  const uint64_t bm = maskOf(board.data(), int(board.size()));
  std::vector<std::pair<uint64_t, float>> boards;
  std::vector<int> deck;
  for (int c = 0; c < 52; c++) if (!(gone & cardBit(c))) deck.push_back(c);
  const int need = 5 - int(board.size()), D = int(deck.size());
  R.exact = true;
  if (need == 0) boards.push_back({bm, 1.f});
  else if (need <= 2) {
    for (int i = 0; i < D; i++) {
      if (need == 1) { boards.push_back({bm | cardBit(deck[i]), 1.f}); continue; }
      for (int j = i + 1; j < D; j++) boards.push_back({bm | cardBit(deck[i]) | cardBit(deck[j]), 1.f});
    }
  } else if (board.empty() && gone == 0 && suitSymmetric(r[0]) && suitSymmetric(r[1])) boards = isoBoards();
  else if (size_t(M[0] + M[1]) <= 24) {
    std::function<void(int, int, uint64_t)> rec = [&](int from, int left, uint64_t m) {
      if (!left) { boards.push_back({m, 1.f}); return; }
      for (int i = from; i <= D - left; i++) rec(i + 1, left - 1, m | cardBit(deck[i]));
    };
    rec(0, need, bm);
  } else {
    R.exact = false;
    Rng g(seed);
    for (int t = 0; t < 120000; t++) {
      uint64_t m = bm; int k = 0;
      while (k < need) { int c = deck[g.below(uint32_t(D))]; if (m & cardBit(c)) continue; m |= cardBit(c); k++; }
      boards.push_back({m, 1.f});
    }
  }
  R.boards = boards.size();
  const int T = pool.size();
  struct Acc { std::vector<double> s[2], m[2]; double win = 0, tie = 0, tot = 0, sq = 0, sum = 0; int n = 0; };
  std::vector<Acc> acc(T);
  for (auto &a : acc) for (int p = 0; p < 2; p++) { a.s[p].assign(H[p], 0); a.m[p].assign(H[p], 0); }
  const int CH = 64;
  const int mh = std::max(H[0], H[1]);
  std::vector<Buffer<float>> bufs(T);
  for (auto &b : bufs) b.resize(size_t(mh) * 2 + (size_t(mh) * 3 + 64) * 8);
  std::vector<Sorter> so0(T), so1(T);
  pool.run(int((boards.size() + CH - 1) / CH), [&](int ci, int t) {
    Acc &a = acc[t];
    float *S = bufs[t].data(), *A = S + mh, *work = A + mh;
    Sorter *so[2] = {&so0[t], &so1[t]};
    std::vector<uint32_t> vals;
    for (size_t b = size_t(ci) * CH; b < std::min(boards.size(), size_t(ci + 1) * CH); b++) {
      const double mult = boards[b].second;
      vals.clear();
      for (int p = 0; p < 2; p++) { so[p]->run(list[p], boards[b].first); for (auto &x : so[p]->v) vals.push_back(x.first); }
      std::sort(vals.begin(), vals.end()); vals.erase(std::unique(vals.begin(), vals.end()), vals.end());
      SideOrder o[2]; SideCards sc[2];
      for (int p = 0; p < 2; p++) { so[p]->number(vals); o[p] = {so[p]->idx.data(), so[p]->rank.data(), int(so[p]->idx.size())}; sc[p] = {c1[p].data(), c2[p].data(), H[p], M[p]}; }
      for (int p = 0; p < 2; p++) {
        const float *in = w[1 - p].data();
        K->showdown(&in, 1, o[1 - p], sc[1 - p], o[p], sc[p], same[p].data(), &S, &A, work);
        double bs = 0, bm2 = 0;
        for (uint16_t h : so[p]->idx) { a.s[p][h] += mult * S[h]; a.m[p][h] += mult * A[h]; bs += double(w[p][h]) * S[h]; bm2 += double(w[p][h]) * A[h]; }
        if (p == 0) { a.sum += bs * mult; a.tot += bm2 * mult; double e = bm2 > 0 ? 0.5 * bs / bm2 : 0.5; a.sq += e * e; a.win += e; a.n++; }
      }
      // Gleichstände: Masse der Paare mit gleichem Rang
      size_t i = 0, j = 0; const auto &v0 = so[0]->v, &v1 = so[1]->v;
      while (i < v0.size() && j < v1.size()) {
        if (v0[i].first < v1[j].first) { i++; continue; }
        if (v1[j].first < v0[i].first) { j++; continue; }
        uint32_t x = v0[i].first; size_t i2 = i, j2 = j;
        while (i2 < v0.size() && v0[i2].first == x) i2++;
        while (j2 < v1.size() && v1[j2].first == x) j2++;
        double cs[52] = {}, tot = 0;
        for (size_t k = j; k < j2; k++) { int h = v1[k].second; double q = w[1][h]; tot += q; cs[c1[1][h]] += q; cs[c2[1][h]] += q; }
        for (size_t k = i; k < i2; k++) { int h = v0[k].second; int s = same[0][h]; double q = tot - cs[c1[0][h]] - cs[c2[0][h]] + (s < H[1] ? w[1][s] : 0.f); a.tie += mult * w[0][h] * q; }
        i = i2; j = j2;
      }
    }
  });
  double sum = 0, tot = 0, tie = 0, e1 = 0, e2 = 0; double n = 0;
  for (auto &a : acc) { sum += a.sum; tot += a.tot; tie += a.tie; e1 += a.win; e2 += a.sq; n += a.n; }
  if (tot <= 0) throw std::runtime_error("Die Ranges schließen sich gegenseitig aus");
  double eq = 0.5 * sum / tot, ti = tie / tot;
  R.side[0].equity = eq; R.side[1].equity = 1 - eq;
  R.side[0].tie = R.side[1].tie = ti;
  R.side[0].win = eq - ti / 2; R.side[1].win = 1 - eq - ti / 2;
  if (!R.exact) R.error = std::sqrt(std::max(0.0, e2 / n - (e1 / n) * (e1 / n)) / n);
  for (int p = 0; p < 2; p++) {
    R.side[p].hand.assign(NCOMBO, -1.f);
    for (int h = 0; h < M[p]; h++) {
      double s = 0, m = 0;
      for (auto &a : acc) { s += a.s[p][h]; m += a.m[p][h]; }
      if (m > 0) R.side[p].hand[list[p][h]] = float(0.5 * s / m);
    }
  }
  return R;
}

EquityResult rangeEquity(const std::vector<Range> &r, const std::vector<int> &board, const std::vector<int> &dead, Pool &pool, uint64_t seed) {
  const int N = int(r.size());
  if (N < 2 || N > 9) throw std::runtime_error("2 bis 9 Spieler");
  uint64_t gone = maskOf(board.data(), int(board.size())) | maskOf(dead.data(), int(dead.size()));
  if (N == 2) return twoRanges(r, board, gone, pool, seed);
  // Mehrere Spieler: Stichprobe über Hände und Boards
  EquityResult R;
  R.side.resize(N);
  std::vector<std::vector<uint16_t>> list(N);
  std::vector<std::vector<double>> cum(N);
  for (int p = 0; p < N; p++) {
    double s = 0;
    for (int i = 0; i < NCOMBO; i++) if (r[p].w[i] > 0 && !((cardBit(COMBO.c1[i]) | cardBit(COMBO.c2[i])) & gone)) { s += r[p].w[i]; list[p].push_back(uint16_t(i)); cum[p].push_back(s); }
    if (list[p].empty()) throw std::runtime_error("Eine Range ist leer (oder alle Hände sind durch bekannte Karten blockiert)");
  }
  const int need = 5 - int(board.size());
  const uint64_t bm = maskOf(board.data(), int(board.size()));
  const int T = pool.size(), CH = 200;
  struct Acc { std::vector<double> win, tie, eq, sq; std::vector<std::vector<float>> hs, hn; uint64_t n = 0; };
  std::vector<Acc> acc(T);
  for (auto &a : acc) { a.win.assign(N, 0); a.tie = a.eq = a.sq = a.win; a.hs.assign(N, std::vector<float>(NCOMBO, 0.f)); a.hn = a.hs; }
  pool.run(CH, [&](int ci, int t) {
    Acc &a = acc[t];
    Rng g(seed * 1000003 + uint64_t(ci));
    int tries = 0;
    for (int it = 0; it < 15000; it++) {
      uint64_t used = gone; int hand[9]; bool ok = true;
      int start = int(g.below(uint32_t(N))); // Reihenfolge wechselt, verworfen wird immer alles
      for (int k = 0; k < N && ok; k++) {
        int p = (start + k) % N;
        double x = g.unit() * cum[p].back();
        size_t i = size_t(std::lower_bound(cum[p].begin(), cum[p].end(), x) - cum[p].begin());
        int c = list[p][std::min(i, list[p].size() - 1)];
        uint64_t m = cardBit(COMBO.c1[c]) | cardBit(COMBO.c2[c]);
        if (m & used) ok = false; else { used |= m; hand[p] = c; }
      }
      if (!ok) { if (++tries < 2000000) it--; continue; }
      uint64_t b = bm;
      for (int k = 0; k < need;) { int c = int(g.below(52)); uint64_t m = cardBit(c); if (used & m) continue; used |= m; b |= m; k++; }
      uint32_t best = 0, v[9]; int cnt = 0;
      for (int p = 0; p < N; p++) { v[p] = evalMask(b | cardBit(COMBO.c1[hand[p]]) | cardBit(COMBO.c2[hand[p]])); if (v[p] > best) { best = v[p]; cnt = 1; } else if (v[p] == best) cnt++; }
      a.n++;
      for (int p = 0; p < N; p++) {
        double e = v[p] == best ? 1.0 / cnt : 0;
        if (e > 0) { if (cnt == 1) a.win[p]++; else a.tie[p]++; }
        a.eq[p] += e; a.sq[p] += e * e; a.hs[p][hand[p]] += float(e); a.hn[p][hand[p]] += 1;
      }
    }
  });
  uint64_t n = 0; for (auto &a : acc) n += a.n;
  if (!n) throw std::runtime_error("Die Ranges schließen sich gegenseitig aus");
  R.boards = n;
  for (int p = 0; p < N; p++) {
    double w = 0, ti = 0, e = 0, q = 0;
    std::vector<float> hs(NCOMBO, 0.f), hn(NCOMBO, 0.f);
    for (auto &a : acc) { w += a.win[p]; ti += a.tie[p]; e += a.eq[p]; q += a.sq[p]; for (int i = 0; i < NCOMBO; i++) { hs[i] += a.hs[p][i]; hn[i] += a.hn[p][i]; } }
    R.side[p].equity = e / double(n); R.side[p].win = w / double(n); R.side[p].tie = ti / double(n);
    R.side[p].hand.assign(NCOMBO, -1.f);
    for (int i = 0; i < NCOMBO; i++) if (hn[i] > 0) R.side[p].hand[i] = hs[i] / hn[i];
    double var = q / double(n) - R.side[p].equity * R.side[p].equity;
    R.error = std::max(R.error, std::sqrt(std::max(0.0, var) / double(n)));
  }
  return R;
}

} // namespace ps
