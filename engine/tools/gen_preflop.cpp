// Erzeugt preflop_eq.inc (Klasse gegen Klasse) und hand_order.inc (Reihenfolge nach Stärke).
#include "../src/equity.hpp"
#include "../src/kernels.hpp"
#include "../src/platform.hpp"
using namespace ps;
int main(int argc, char **argv) {
  selectKernels();
  Pool pool(cpuThreads());
  std::vector<double> eq;
  double t0 = nowSeconds();
  computeClassEquity(pool, eq);
  std::string dir = argc > 1 ? argv[1] : ".";
  std::string out;
  for (int i = 0; i < NCLASS; i++) { for (int j = 0; j < NCLASS; j++) out += std::to_string(int(eq[i * NCLASS + j] * 60000 + 0.5)) + ","; out += "\n"; }
  writeFile(dir + "/preflop_eq.inc", out);
  // Stärke: Equity gegen beliebige Hände und gegen die jeweils besten 25 %, dazu etwas Spielbarkeit
  std::vector<double> sc(NCLASS, 0);
  std::vector<double> w(NCLASS, 1);
  for (int round = 0; round < 4; round++) {
    std::vector<double> e(NCLASS), base(NCLASS);
    for (int i = 0; i < NCLASS; i++) {
      double s = 0, m = 0, s1 = 0, m1 = 0;
      for (int j = 0; j < NCLASS; j++) { double q = classPairs(i, j); s += w[j] * q * eq[i * NCLASS + j]; m += w[j] * q; s1 += q * eq[i * NCLASS + j]; m1 += q; }
      e[i] = s / m; base[i] = s1 / m1;
    }
    for (int i = 0; i < NCLASS; i++) {
      int r = i / 13, c = i % 13; bool pair = r == c, suited = c > r; int gap = std::abs(r - c) - 1, lo = std::max(r, c);
      double play = pair ? 0.012 : (suited ? 0.035 : 0) + (gap <= 0 && lo < 12 ? 0.018 : gap == 1 ? 0.012 : gap == 2 ? 0.006 : 0);
      sc[i] = 0.5 * e[i] + 0.5 * base[i] + play;
    }
    std::vector<int> o(NCLASS); for (int i = 0; i < NCLASS; i++) o[i] = i;
    std::sort(o.begin(), o.end(), [&](int a, int b) { return sc[a] > sc[b]; });
    double n = 0; std::fill(w.begin(), w.end(), 0.0);
    for (int k : o) { if (n > 0.25 * NCOMBO) break; w[k] = 1; n += COMBO.clsCount[k]; }
    if (round == 3) {
      std::string t = "\""; int k = 0;
      for (int x : o) { t += className(x) + " "; if (++k % 20 == 0) t += "\"\n\""; }
      writeFile(dir + "/hand_order.inc", t + "\"\n");
    }
  }
  auto cl = [](const char *a) { Range r = parseRange(a); for (int i = 0; i < NCOMBO; i++) if (r.w[i] > 0) return int(COMBO.cls[i]); return 0; };
  const char *P[][2] = {{"AA", "KK"}, {"AKs", "QQ"}, {"AKo", "22"}, {"72o", "AA"}, {"JTs", "AKo"}, {"AA", "AKs"}};
  for (auto &p : P) printf("%s gegen %s: %.4f\n", p[0], p[1], eq[cl(p[0]) * NCLASS + cl(p[1])]);
  printf("%.1f s\n", nowSeconds() - t0);
}
