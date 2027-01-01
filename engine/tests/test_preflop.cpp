// Preflop-Solver: Push/Fold zu zweit gegen bekannte Nash-Werte, ICM gegen Handrechnung, volle Tische auf Plausibilität.
#include "../src/equity.hpp"
#include "../src/kernels.hpp"
#include "../src/platform.hpp"
#include "../src/preflop.hpp"
#include <filesystem>
#include <map>
using namespace ps;
static int bad = 0;
static void check(bool ok, const char *what) { printf("%s %s\n", ok ? "ok    " : "FEHLER", what); bad += !ok; }
static double pct(const Preflop &p, int node, int a) { double s = 0; for (int h = 0; h < NCLASS; h++) s += p.freq(node, a, h) * COMBO.clsCount[h]; return s / NCOMBO * 100; }
// Unabhängig vom Solver: was gewinnt die beste Gegenstrategie beider Seiten zusammen? 0 = Gleichgewicht
static double exploit(const Preflop &P, double s) {
  const int r = P.t[0].nAct - 1, b = P.t[0].first + r;
  double sb = 0, bb = 0;
  for (int a = 0; a < NCLASS; a++) {
    double m = 0, push = 0, call = 0, pushed = 0;
    for (int o = 0; o < NCLASS; o++) {
      const double q = classPairs(a, o), e = classEquity(a, o), c = P.freq(b, 1, o), u = P.freq(0, r, o);
      m += q; push += q * (c * (2 * s * e - s) + (1 - c)); call += q * u * (2 * s * e - s); pushed += q * u;
    }
    push /= m; call /= m; pushed /= m;
    const double w = double(COMBO.clsCount[a]) / NCOMBO;
    sb += w * std::max(push, -0.5); bb += w * (std::max(call, -pushed) + (1 - pushed) * 0.5);
  }
  return sb + bb;
}
int main(int argc, char **argv) {
  selectKernels(); Pool pool(argc > 1 ? atoi(argv[1]) : cpuThreads());
  auto v = icmValues({5000, 3000, 2000}, {50, 30, 20}); // bekannte Werte: 38.39, 32.75, 28.86
  printf("ICM %.2f %.2f %.2f\n", v[0], v[1], v[2]); check(std::fabs(v[0] - 38.39) < 0.01 && std::fabs(v[1] - 32.75) < 0.01, "ICM drei Spieler");
  for (float k : {2.f, 5.f, 10.f, 15.f, 20.f}) {
    PfConfig c; c.n = 2; c.stack = {k}; c.pushFold = true; c.tremble = 0; c.iterations = 1500;
    Preflop P(c); P.solve(pool);
    const int r = P.t[0].nAct - 1, n2 = P.t[0].first + r;
    const double a = pct(P, 0, r), b = pct(P, n2, 1), x = exploit(P, k);
    printf("%g bb: Push %.1f %%, Call %.1f %%, Wert SB %.4f, ausnutzbar %.5f bb\n", double(k), a, b, P.value(0), x);
    check(x > -1e-4 && x < 2e-3, "Push/Fold ist ein Gleichgewicht");
    check(std::fabs(P.value(0) + P.value(1)) < 1e-3, "Nullsumme");
    if (k == 10.f) check(std::fabs(a - 58.3) < 0.5 && std::fabs(b - 37.4) < 0.5, "10 bb wie veröffentlicht (58,3 / 37,4)");
  }
  // Antes und ungleiche Stacks: ohne Rake darf kein Chip verschwinden oder entstehen
  for (int k = 0; k < 4; k++) {
    PfConfig c; c.n = 3; c.stack = k == 0 ? std::vector<float>{10, 9, 12} : k == 1 ? std::vector<float>{4, 25, 7} : k == 2 ? std::vector<float>{1.5f, 0.8f, 30} : std::vector<float>{20, 20, 1.6f};
    c.ante = k == 1 ? 0.125f : 0; c.bbAnte = k == 1 ? 0 : 1; c.pushFold = true; c.iterations = 300; Preflop P(c); P.solve(pool); double s = 0; for (int p = 0; p < 3; p++) s += P.value(p);
    printf("Ante-Fall %d: Summe der Werte %.5f bb\n", k, s); check(std::fabs(s) < 0.02, "Summe null mit Ante"); // Equity zu dritt ist auf wenige Prozent genau
  }
  { // BB-Ante: SB schiebt 9 bb, der BB hat 12 und 1 bb Ante tot im Pot. Ein Fold des BB bringt dem SB 2 bb.
    PfConfig c; c.n = 2; c.stack = {9, 12}; c.bbAnte = 1; c.pushFold = true; c.iterations = 1500; Preflop P(c); P.solve(pool); const int r = P.t[0].nAct - 1, b = P.t[0].first + r;
    double worst = 0; for (int h = 0; h < NCLASS; h++) { double e = 0, m = 0, f = 0; for (int o = 0; o < NCLASS; o++) { const double q = classPairs(h, o), u = P.freq(b, 1, o); m += q; f += q * (1 - u) * 2; e += q * u * (2 * 9 + 1) * classEquity(h, o) - q * u * 9; } worst = std::max(worst, std::fabs((e + f) / m - P.ev(0, r, h))); }
    printf("BB-Ante: größte Abweichung zur Handrechnung %.4f bb\n", worst); check(worst < 0.03, "All-in mit BB-Ante wie von Hand gerechnet");
  }
  if (argc > 2) { printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad); return bad != 0; }
  for (int n : {6, 3, 2}) {
    PfConfig c; c.n = n; c.stack = {100}; c.rake = 0.05f; c.iterations = 300; if (n == 2) c.openBtn = 2.5f;
    double t0 = nowSeconds(); Preflop P(c); std::map<int, int> kinds; for (auto &x : P.t) kinds[int(x.kind)]++;
    printf("%d Spieler: %zu Knoten (%d Entscheidungen, %d Folds, %d Flops, %d All-ins), %.0f MB, Aufbau %.1f s\n", n, P.t.size(), kinds[0], kinds[1], kinds[2], kinds[3], P.memory() / 1e6, nowSeconds() - t0);
    P.solve(pool); printf("  gerechnet in %.1f s, Werte", nowSeconds() - t0); double s = 0; for (int p = 0; p < n; p++) { printf(" %s %.3f", P.pos(p).c_str(), P.value(p)); s += P.value(p); } printf(" (Summe %.3f)\n", s);
    int node = 0; for (int p = 0; p < n - 1; p++) { const PfNode &x = P.t[node]; printf("  %s zuerst dran:", P.pos(p).c_str()); for (int a = 0; a < x.nAct; a++) printf(" %s %.1f%%", actStr(P.t[x.first + a].act).c_str(), pct(P, node, a)); printf("\n"); int r = x.first + x.nAct - 1; // BB gegen dieses Open
      int z = r; while (P.t[z].kind == PfKind::Act && P.t[z].player != n - 1) z = P.t[z].first; if (P.t[z].kind == PfKind::Act) { printf("     BB dagegen:"); for (int a = 0; a < P.t[z].nAct; a++) printf(" %s %.1f%%", actStr(P.t[P.t[z].first + a].act).c_str(), pct(P, z, a)); printf("\n"); }
      if (p < n - 2) { int q = r; printf("     %s dagegen:", P.pos(P.t[q].player).c_str()); for (int a = 0; a < P.t[q].nAct; a++) printf(" %s %.1f%%", actStr(P.t[P.t[q].first + a].act).c_str(), pct(P, q, a)); printf("\n"); }
      node = x.first; }
    std::string f = (std::filesystem::temp_directory_path() / "pokersolver_test_pf.bin").string(); double t1 = nowSeconds(); P.save(f); Preflop Q(c); bool ok = Q.load(f); std::string d; readFile(f, d); printf("  Datei %.1f MB, Laden %.2f s\n", d.size() / 1e6, nowSeconds() - t1); check(ok && std::fabs(Q.freq(0, 0, 0) - P.freq(0, 0, 0)) < 0.01, "Speichern und Laden");
  }
  printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad); return bad != 0;
}
