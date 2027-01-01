// Misst mit dem Schnell-Solver, wie viel vom Pot jede Startklasse nach dem Flop
// wirklich bekommt, und passt ein kleines Modell daran an (postflop_model.inc).
//   Anteil = Equity + D,  D = Summe Koeffizient * Merkmal
// Die Ranges stammen aus eigenen Preflop-Lösungen mit vielen Tiefen und Spielerzahlen.
//   gen_model messen <Datei> <Sekunden> [Preflop-Durchgänge]   misst und hängt Zeilen an
//   gen_model anpassen <Datei> <Zielordner>                    rechnet die Koeffizienten aus
//   gen_model dritte <Zielordner>                              Modell für drei Spieler
#include "../src/equity.hpp"
#include "../src/kernels.hpp"
#include "../src/platform.hpp"
#include "../src/preflop.hpp"
#include "../src/preflop_model.hpp"
#include "../src/quick.hpp"
#include <cstring>
#include <fstream>
using namespace ps;

struct Row { float eq, g, spr, reach, y, n; int32_t leaf; uint8_t cls, opp, role, check; };
struct Task { std::vector<std::array<float, NCLASS>> r; float pot; std::vector<float> rem; int leaf; bool check; int flops; std::string name; };

static std::vector<double> solveLs(std::vector<std::vector<double>> A, std::vector<double> b) {
  const int n = int(b.size());
  for (int i = 0; i < n; i++) {
    int p = i; for (int r = i + 1; r < n; r++) if (std::fabs(A[r][i]) > std::fabs(A[p][i])) p = r;
    std::swap(A[i], A[p]); std::swap(b[i], b[p]);
    for (int r = 0; r < n; r++) if (r != i) { double f = A[r][i] / A[i][i]; for (int c = i; c < n; c++) A[r][c] -= f * A[i][c]; b[r] -= f * b[i]; }
  }
  for (int i = 0; i < n; i++) b[i] /= A[i][i];
  return b;
}


// Ranges aller Spieler an einem Knoten
static std::vector<std::array<float, NCLASS>> rangesAt(const Preflop &P, int node) {
  std::vector<std::array<float, NCLASS>> r(size_t(P.cfg.n)); for (auto &x : r) x.fill(1.f);
  std::vector<int> way; for (int i = node; i > 0; i = P.t[i].parent) way.push_back(i);
  for (auto it = way.rbegin(); it != way.rend(); ++it) {
    const PfNode &x = P.t[P.t[*it].parent]; float w[NCLASS]; P.played(P.t[*it].parent, *it - x.first, w);
    for (int c = 0; c < NCLASS; c++) r[size_t(x.player)][c] *= w[c];
  }
  return r;
}

static int measure(const std::string &file, double seconds, int its) {
  Pool pool(cpuCores(), true);
  std::vector<Task> tasks; Rng rng{uint64_t(unixTime())}; int leafNo = int(rng.next() & 0x3FFFFFFF);
  double t0 = nowSeconds();
  const float depth[] = {10, 14, 18, 24, 32, 45, 65, 100, 150, 220};
  for (int n : {2, 3, 4, 6, 9}) for (float d : depth) {
    if (its < 10 && (n > 3 || d > 20)) continue; // Kurzprobe
    if (n == 9 && d != 18 && d != 45 && d != 100) continue;
    PfConfig c; c.n = n; c.stack.assign(size_t(n), d); c.iterations = its; c.rake = rng.unit() < 0.6 ? 0.05f : 0.f;
    const float op[] = {2.f, 2.2f, 2.5f, 3.f}; c.open = c.openBtn = op[rng.below(4)]; if (n == 2) c.openSb = c.open;
    Preflop P(c); P.solve(pool);
    std::vector<std::pair<double, int>> two, three;
    for (size_t i = 0; i < P.t.size(); i++) {
      const PfNode &x = P.t[i]; if (x.kind != PfKind::Flop || P.reachProb(int(i)) < 2e-5) continue;
      const int k = n - popcount(x.folded); const double key = std::log(std::max(1e-12, rng.unit())) / std::pow(P.reachProb(int(i)), 0.35);
      (k == 2 ? two : three).push_back({key, int(i)});
    }
    auto pick = [&](std::vector<std::pair<double, int>> &v, size_t m) {
      std::sort(v.rbegin(), v.rend()); if (v.size() > m) v.resize(m);
      for (auto &[key, i] : v) {
        const PfNode &x = P.t[i]; auto r = rangesAt(P, i); Task t; std::vector<int> who; for (int p = 0; p < n; p++) if (!(x.folded >> p & 1)) who.push_back(p);
        if (who.size() > 3) continue;
        std::sort(who.begin(), who.end(), [&](int a, int b) { return P.postOrder(a) < P.postOrder(b); });
        t.pot = 0; for (int p = 0; p < n; p++) t.pot += x.put[p];
        for (int p : who) { t.r.push_back(r[size_t(p)]); t.rem.push_back(d - x.put[p]); }
        t.leaf = leafNo++; t.check = rng.unit() < 0.03; t.flops = t.check ? 60 : 4; t.name = std::to_string(n) + " Spieler " + std::to_string(int(d)) + " bb " + P.history(i); tasks.push_back(t);
      }
    };
    pick(two, 60); pick(three, 18);
  }
  std::vector<std::pair<int, int>> jobs; for (size_t i = 0; i < tasks.size(); i++) for (int f = 0; f < tasks[i].flops; f += 4) jobs.push_back({int(i), f});
  for (size_t i = jobs.size(); i > 1; i--) std::swap(jobs[i - 1], jobs[rng.below(uint32_t(i))]);
  printf("%zu Endknoten, %zu Aufträge, Preflop %.0f s\n", tasks.size(), jobs.size(), nowSeconds() - t0); fflush(stdout);
  std::ofstream out(toPath(file), std::ios::binary | std::ios::app); std::mutex mx; std::atomic<int> done{0}; t0 = nowSeconds();
  const uint64_t base = rng.next();
  pool.run(int(jobs.size()), [&](int ji, int) {
    if (nowSeconds() - t0 > seconds) return;
    const Task &T = tasks[size_t(jobs[ji].first)]; const int n = int(T.r.size()); Rng g(base + uint64_t(ji) * 977);
    std::vector<std::array<double, NCLASS>> sum(size_t(n), std::array<double, NCLASS>{}), cnt = sum;
    for (int f = 0; f < 4; f++) {
      QuickConfig q; uint64_t used = 0; while (q.board.size() < 3) { int c = int(g.below(52)); if (used & cardBit(c)) continue; used |= cardBit(c); q.board.push_back(c); }
      q.pot = T.pot; q.rem = T.rem; q.hero = -1; q.villainBets = {0.6f}; q.iterations = n == 2 ? 300 : 140; q.batch = 4; q.riversPerTurn = 4; q.hsLevels = 20; q.riverK = 50; q.seed = g.next();
      // Von jeder Klasse nur ein paar Kombinationen, dafür mit höherem Gewicht
      std::array<uint8_t, NCOMBO> keep{}; std::array<std::vector<int>, NCLASS> of; for (int c = 0; c < NCOMBO; c++) of[COMBO.cls[c]].push_back(c);
      for (auto &v : of) { const size_t m = v.size() == 12 ? 4 : v.size() == 6 ? 3 : 4; for (size_t k = 0; k < m; k++) { std::swap(v[k], v[k + g.below(uint32_t(v.size() - k))]); keep[size_t(v[k])] = uint8_t(v.size() / m); } }
      for (int p = 0; p < n; p++) { Range r; for (int c = 0; c < NCOMBO; c++) r.w[c] = keep[size_t(c)] ? float(keep[size_t(c)]) * std::max(T.r[size_t(p)][COMBO.cls[c]], 1e-4f) : 0.f; q.range.push_back(r); }
      Quick Q(q); Q.solve();
      QuickConfig e = q; e.villainBets = {}; for (float &x : e.rem) x = 0.01f * T.pot; e.iterations = 0; Quick E(e); E.solve();
      for (int p = 0; p < n; p++) { Q.evaluate(p); E.evaluate(p); for (int h = 0; h < Q.M[p]; h++) { const int c = COMBO.cls[Q.combo[p][h]]; sum[size_t(p)][c] += (Q.rootEv[p][h] - E.rootEv[p][h]) / T.pot; cnt[size_t(p)][c] += 1; } }
    }
    // Equity und Range-Vorteil genau so, wie der Preflop-Solver sie berechnet
    std::vector<std::array<double, NCLASS>> eq(static_cast<size_t>(n)); std::vector<double> own(static_cast<size_t>(n)); double all = 0;
    for (int p = 0; p < n; p++) {
      double a = 0, b = 0;
      for (int h = 0; h < NCLASS; h++) { double e2[2] = {}, mass = 1; int k = 0; for (int j = 0; j < n; j++) if (j != p) { double s = 0, m = 0; for (int o = 0; o < NCLASS; o++) { const double w = T.r[size_t(j)][o] * classPairs(h, o); s += w * classEquity(h, o); m += w; } e2[k++] = m > 0 ? s / m : 0.5; mass *= m; }
        eq[size_t(p)][h] = n == 2 ? e2[0] : equityThree(h, e2[0], e2[1]); const double w = T.r[size_t(p)][h] * COMBO.clsCount[h] * mass; a += w * eq[size_t(p)][h]; b += w; }
      own[size_t(p)] = b > 0 ? a / b : 1.0 / n; all += own[size_t(p)];
    }
    float eff; { auto s = T.rem; std::sort(s.rbegin(), s.rend()); eff = s[1]; }
    std::vector<Row> rows;
    for (int p = 0; p < n; p++) for (int h = 0; h < NCLASS; h++) if (cnt[size_t(p)][h] > 0) rows.push_back({float(eq[size_t(p)][h]), float(n * own[size_t(p)] / all - 1), eff / T.pot, T.r[size_t(p)][h], float(sum[size_t(p)][h] / cnt[size_t(p)][h]), float(cnt[size_t(p)][h]), T.leaf, uint8_t(h), uint8_t(n - 1), uint8_t(p == n - 1 ? 1 : p == 0 ? 0 : 2), uint8_t(T.check)});
    std::lock_guard<std::mutex> l(mx); out.write(reinterpret_cast<const char *>(rows.data()), std::streamsize(rows.size() * sizeof(Row)));
    if (++done % 200 == 0) { printf("%d Aufträge, %.0f s\n", int(done), nowSeconds() - t0); fflush(stdout); }
  });
  printf("fertig: %d Aufträge in %.0f s\n", int(done), nowSeconds() - t0);
  return 0;
}

static int fit(const std::string &file, const std::string &dir) {
  std::string raw; if (!readFile(file, raw)) return 1;
  std::vector<Row> R(raw.size() / sizeof(Row)); std::memcpy(R.data(), raw.data(), R.size() * sizeof(Row));
  const int F = PM_FEATURES; std::string out;
  for (int role = 0; role < 3; role++) {
    std::vector<std::vector<double>> A(F, std::vector<double>(F, 0)); std::vector<double> b(F, 0); double f[PM_FEATURES]; size_t used = 0;
    for (const Row &x : R) { if (x.role != role || x.check) continue; used++; pmFeatures(x.cls, x.eq, x.spr, x.opp, x.g, f); const double w = COMBO.clsCount[x.cls] * (0.1 + x.reach); for (int i = 0; i < F; i++) { b[i] += w * f[i] * x.y; for (int j = 0; j < F; j++) A[i][j] += w * f[i] * f[j]; } }
    for (int i = 0; i < F; i++) A[i][i] += 2e-4 * double(used) * (i % PM_TERMS >= PM_CLASS ? 0.3 : 1);
    const auto co = solveLs(A, b);
    // Prüffälle: viele Flops je Endknoten, dadurch kaum Rauschen
    std::map<std::pair<int, int>, std::array<double, 6>> m;
    for (const Row &x : R) { if (x.role != role || !x.check) continue; auto &z = m[{x.leaf, x.cls}]; z[0] += x.y * x.n; z[1] += x.n; z[2] = x.eq; z[3] = x.g; z[4] = x.spr; z[5] = x.reach + 1000 * x.opp; }
    double s0 = 0, s1 = 0, w0 = 0, bias = 0; std::map<int, std::array<double, 3>> bySpr;
    for (auto &[k, z] : m) { const int opp = int(z[5] / 1000); const double reach = z[5] - 1000 * opp, y = z[0] / z[1]; pmFeatures(k.second, z[2], z[4], opp, z[3], f); double p = 0; for (int i = 0; i < F; i++) p += co[i] * f[i]; const double w = COMBO.clsCount[k.second] * (0.02 + reach); s0 += w * y * y; s1 += w * (y - p) * (y - p); bias += w * (p - y); w0 += w; auto &q = bySpr[z[4] < 1 ? 0 : z[4] < 3 ? 1 : z[4] < 8 ? 3 : 8]; q[0] += w * (y - p) * (y - p); q[1] += w; q[2] += w * (p - y); }
    printf("Rolle %d: %zu Zeilen, Prüffälle %zu: ohne Modell %.4f, mit %.4f vom Pot, Versatz %+.4f;", role, used, m.size(), std::sqrt(s0 / w0), std::sqrt(s1 / w0), bias / w0);
    for (auto &[k, q] : bySpr) printf(" SPR ab %d: %.4f (%+.4f)", k, std::sqrt(q[0] / q[1]), q[2] / q[1]);
    printf("\n");
    out += "{"; for (double x : co) { char t[32]; snprintf(t, 32, "%.6ff,", x); out += t; } out += "},\n";
  }
  return writeFile(dir + "/postflop_model.inc", out) ? 0 : 1;
}

static int fitThree(const std::string &dir) {
  Pool pool(cpuThreads(), true); const char *any = "random"; std::string out;
  const char *btn = "22+,A2s+,K2s+,Q4s+,J6s+,T6s+,96s+,85s+,75s+,64s+,53s+,A3o+,K8o+,Q9o+,J9o+,T8o+,98o", *co = "22+,A2s+,K5s+,Q8s+,J8s+,T8s+,97s+,86s+,76s,65s,A8o+,KTo+,QTo+,JTo", *utg = "44+,A2s+,K9s+,Q9s+,J9s+,T9s,98s,87s,76s,65s,ATo+,KJo+,QJo";
  const char *bbB = "22-88,A2s-A9s,K2s-KTs,Q4s-QTs,J7s+,T7s+,96s+,85s+,75s+,64s+,54s,A2o-ATo,K9o+,Q9o+,J9o+,T9o,98o", *bbU = "22-JJ,A2s-AQs,K9s+,Q9s+,J9s+,T8s+,97s+,86s+,75s+,65s,54s,AJo-AQo,KQo", *sb = "22+,A2s+,K2s+,Q5s+,J7s+,T7s+,96s+,86s+,75s+,64s+,54s,A2o+,K8o+,Q9o+,J9o+,T9o";
  const char *b3 = "TT+,AJs+,A2s-A5s:0.6,KTs+:0.6,QTs+:0.5,JTs:0.5,T9s:0.4,AQo+,KJo:0.3", *c3 = "22-99:0.7,TT-JJ,A7s-AQs,A2s-A6s:0.5,K9s+,Q9s+,J9s+,T8s+,97s+,86s+,76s,65s,AJo-AQo,KQo", *b4 = "KK+,AKs,AKo:0.7,QQ:0.6,A5s:0.8,A4s:0.5,KQs:0.3", *c4 = "TT-QQ,AKs:0.5,AQs,AKo:0.5,KQs:0.7,AJs:0.5,99:0.4,JTs:0.4";
  const char *cold = "22-JJ,ATs-AQs,A5s,KTs+,QTs+,JTs,T9s,98s,87s,76s,AQo,KQo", *limp = "22-88,A2s-A8s,K2s-K9s,Q5s-QTs,J6s+,T6s+,96s+,85s+,74s+,64s+,53s+,A2o-A9o,K6o+,Q8o+,J8o+,T8o+,97o+,87o";
  // Equity gegen zwei Gegner
  std::vector<std::vector<double>> A3(M3_FEATURES, std::vector<double>(M3_FEATURES, 0)); std::vector<double> b3v(M3_FEATURES, 0); std::vector<std::array<double, M3_FEATURES + 1>> pts; std::vector<std::vector<std::array<double, M3_FEATURES + 1>>> tp(pool.size());
  const std::vector<const char *> rs = {btn, co, utg, bbB, bbU, b3, c3, cold, limp, any, b4, c4};
  pool.run(NCLASS * 8, [&](int i, int w) {
    static thread_local Pool self(1);
    Rng r2(uint64_t(i) * 7 + 3); int h = i % NCLASS; float cl[NCLASS] = {}; cl[h] = 1;
    Range me = Range::fromClasses(cl), r1 = parseRange(rs[r2.below(uint32_t(rs.size()))]), r3 = parseRange(rs[r2.below(uint32_t(rs.size()))]);
    auto c1 = r1.classes(), c2 = r3.classes(); double e[2]; int k = 0;
    for (auto *c : {&c1, &c2}) { double s = 0, m = 0; for (int o = 0; o < NCLASS; o++) { double q = (*c)[o] * classPairs(h, o); s += q * classEquity(h, o); m += q; } e[k++] = s / m; }
    // eigene Stichprobe, 60.000 Versuche reichen
    Rng g2(uint64_t(i) + 99); double win = 0; int N = 0; std::vector<int> l0, l1, l2; std::vector<double> q1, q2; double t1 = 0, t2 = 0;
    for (int c = 0; c < NCOMBO; c++) { if (me.w[c] > 0) l0.push_back(c); if (r1.w[c] > 0) { l1.push_back(c); q1.push_back(t1 += r1.w[c]); } if (r3.w[c] > 0) { l2.push_back(c); q2.push_back(t2 += r3.w[c]); } }
    while (N < 60000) { int a = l0[g2.below(uint32_t(l0.size()))], b1 = l1[std::min<size_t>(l1.size() - 1, size_t(std::lower_bound(q1.begin(), q1.end(), g2.unit() * t1) - q1.begin()))], c = l2[std::min<size_t>(l2.size() - 1, size_t(std::lower_bound(q2.begin(), q2.end(), g2.unit() * t2) - q2.begin()))];
      uint64_t m0 = cardBit(COMBO.c1[a]) | cardBit(COMBO.c2[a]), m1 = cardBit(COMBO.c1[b1]) | cardBit(COMBO.c2[b1]), m2 = cardBit(COMBO.c1[c]) | cardBit(COMBO.c2[c]); if ((m0 & m1) || (m0 & m2) || (m1 & m2)) continue; uint64_t used = m0 | m1 | m2, bd = 0; for (int k2 = 0; k2 < 5;) { uint64_t x = cardBit(int(g2.below(52))); if (used & x) continue; used |= x; bd |= x; k2++; }
      uint32_t v0 = evalMask(m0 | bd), v1 = evalMask(m1 | bd), v2 = evalMask(m2 | bd); if (v0 >= v1 && v0 >= v2) win += 1.0 / (1 + (v0 == v1) + (v0 == v2)); N++; }
    double y = win / N; y = std::log(y / (1 - y)); std::array<double, M3_FEATURES + 1> p; double f[M3_FEATURES]; m3Features(h, e[0], e[1], f); for (int k2 = 0; k2 < M3_FEATURES; k2++) p[k2] = f[k2]; p[M3_FEATURES] = y; tp[w].push_back(p);
  });
  for (auto &t : tp) pts.insert(pts.end(), t.begin(), t.end());
  for (auto &p : pts) for (int i = 0; i < M3_FEATURES; i++) { b3v[i] += p[i] * p[M3_FEATURES]; for (int j = 0; j < M3_FEATURES; j++) A3[i][j] += p[i] * p[j]; }
  for (int i = 0; i < M3_FEATURES; i++) A3[i][i] += 1e-6;
  auto c3v = solveLs(A3, b3v); double er = 0, mxe = 0; for (auto &p : pts) { double z = 0; for (int i = 0; i < M3_FEATURES; i++) z += c3v[i] * p[i]; double d = 1 / (1 + std::exp(-z)) - 1 / (1 + std::exp(-p[M3_FEATURES])); er += d * d; mxe = std::max(mxe, std::fabs(d)); }
  printf("Equity zu dritt: Fehler %.4f, größter %.4f\n", std::sqrt(er / double(pts.size())), mxe);
  out.clear(); for (double x : c3v) { char t[32]; snprintf(t, 32, "%.6ff,", x); out += t; } writeFile(dir + "/multiway_model.inc", out + "\n");
  (void)sb;
  return 0;
}

int main(int argc, char **argv) {
  selectKernels();
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "messen" && argc > 3) return measure(argv[2], std::atof(argv[3]), argc > 4 ? std::atoi(argv[4]) : 120);
  if (what == "anpassen" && argc > 3) return fit(argv[2], argv[3]);
  if (what == "dritte" && argc > 2) return fitThree(argv[2]);
  puts("gen_model messen <Datei> <Sekunden> | anpassen <Datei> <Ordner> | dritte <Ordner>");
  return 1;
}
