// Hand-Analyse: eine Hand allein auswerten wie die ganze Range, River gegen den genauen Solver, gleiches Ergebnis bei Wiederholung.
// Aufruf: test_review <arbeitsordner> <dateien...>
#include "../src/kernels.hpp"
#include "../src/platform.hpp"
#include "../src/review.hpp"
#include "../src/spot.hpp"
using namespace ps;
static int bad = 0;
static void check(bool ok, const std::string &w) { printf("%s %s\n", ok ? "ok    " : "FEHLER", w.c_str()); bad += !ok; }
int main(int argc, char **argv) {
  selectKernels(); const std::string dir = argc > 1 ? argv[1] : "."; makeDirs(dir + "/preflop"); PreflopBook book(dir + "/preflop"); Pool pool(cpuCores()); ReviewSettings set; std::vector<Hand> hs;
  for (int i = 2; i < argc; i++) { std::string t; readFile(argv[i], t); ParseStats st; parseHands(t, st, [&](Hand &&h) { hs.push_back(std::move(h)); }); }
  check(!hs.empty(), std::to_string(hs.size()) + " Hände gelesen"); int n = 0, post = 0, rivers = 0; double worst = 0, gap = 0;
  for (auto &h : hs) {
    if (post >= 24) break;
    ReviewEffort e; e.opinions = 1; ReviewHook k; std::vector<std::pair<double, double>> pairs;
    // Auf dem River sind beide Verfahren genau: die EVs der eigenen Hand müssen zusammenpassen
    k.post = [&](const Decision &d, const Quick &Q, int node, int hero, const std::vector<std::string> &) {
      if (d.street != 3 || Q.n != 2 || node != 0 || rivers >= 4) return; (void)hero; rivers++; const double pot = Q.cfg.pot;
      auto solve = [&](int runs, float rake, float slip, double &a, double &b) { QuickConfig q = Q.cfg; if (runs) q.iterations = runs; q.rake = rake; q.tremble = slip; Quick F(q); F.solve(); F.evaluate(0); F.evaluate(1); a = F.averageValue(0); b = F.averageValue(1); };
      double a, b, x, y; solve(3000, 0, 0, a, b); check(std::fabs(a + b - pot) < 0.002 * pot, "River ohne Rake: beide Seiten teilen sich den Pot (" + std::to_string((a + b) / pot) + ")");
      solve(3000, Q.cfg.rake, 0, a, b); solve(0, Q.cfg.rake, Q.cfg.tremble, x, y); gap = std::max({gap, std::fabs(a - x) / pot, std::fabs(b - y) / pot});
    };
    const HandReview a = reviewHand(h, book, pool, set, e, &k), b = reviewHand(h, book, pool, set, e), c = reviewHand(h, book, pool, set, e);
    if (a.decisions.size() != b.decisions.size() || b.decisions.size() != c.decisions.size()) { check(false, "gleich viele Entscheidungen, Hand " + h.id); continue; }
    for (size_t d = 0; d < a.decisions.size(); d++) { const Decision &x = a.decisions[d], &y = b.decisions[d], &z = c.decisions[d]; if (x.street) post++; for (size_t o = 0; o < x.options.size(); o++) { n++; worst = std::max({worst, double(std::fabs(x.options[o].ev - y.options[o].ev)), double(std::fabs(z.options[o].ev - y.options[o].ev))}); } }
  }
  printf("%d Werte aus %d Entscheidungen nach dem Flop, größter Unterschied %.6f bb; %d River, Abstand der Mittelwerte höchstens %.2f %% vom Pot\n", n, post, worst, rivers, gap * 100);
  check(worst < 1e-3, "eine Hand allein und die ganze Range geben dieselben Werte, auch beim zweiten Mal"); check(gap < 0.03, "kurze und lange Rechnung am River passen zusammen");
  printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad); return bad != 0;
}
