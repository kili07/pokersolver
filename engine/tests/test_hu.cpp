// Prüft den Heads-up-Solver an exakt bekannten Lösungen und an sich selbst.
#include "../src/hu.hpp"
#include "../src/platform.hpp"
using namespace ps;
static int fails = 0;
#define CHECK(c, ...) do { bool ok_ = (c); if (!ok_) fails++; printf("%s ", ok_ ? "  ok " : "FEHL "); printf(__VA_ARGS__); printf("\n"); } while (0)

static double rootEV(HuSolver &s, int p, Pool &pool, HuSolver::StreetView &v) {
  (void)pool;
  double n = 0, d = 0;
  for (int h = 0; h < s.hs[p].m; h++) { n += double(s.hs[p].w[h]) * v.cfv[p][0][h]; d += double(s.hs[p].w[h]) * v.mass[p][0][h]; }
  return n / d;
}

int main(int argc, char **argv) {
  selectKernels(!(argc > 1 && std::string(argv[1]) == "basis"));
  printf("Kern: %s, %d Threads\n", K->name, cpuThreads());
  Pool pool(cpuThreads()), one(1);

  { // Polarisierte Range gegen Bluffcatcher am River, Pot 1, Einsatz b: bekannte Lösung
    for (float b : {0.5f, 1.f, 2.f}) {
      HuConfig c;
      c.board = parseCards("Ks7h2d2c8s");
      c.range[0] = parseRange("KK,5h4h,5d4d,5c4c,5s4s,6h5h,6d5d,6c5c,6s5s");
      c.range[1] = parseRange("AA");
      c.tree.pot = 1; c.tree.stack = b;
      c.tree.sizes[2][0].bet = parseSizes("a");
      c.tree.sizes[2][1].bet = parseSizes("a");
      HuSolver s(c);
      for (int i = 0; i < 2000; i++) s.iterate(one);
      HuSolver::StreetView v; s.viewStreet(0, 0, s.hs[0].w.data(), s.hs[1].w.data(), one, v);
      double e = s.exploitability(one), ev = rootEV(s, 0, one, v);
      double want = 3 * (1 + b / (1 + b)) / 11; // Nuts gewinnen Pot + b*Callquote
      // Bluffanteil und Callquote
      auto &r = s.bt.trees[0].n[0]; double nuts = 0, air = 0;
      for (int h = 0; h < s.hs[0].m; h++) (COMBO.cls[s.hs[0].combo[h]] == classOf(mkCard(11, 0), mkCard(11, 1)) ? nuts : air) += v.sigma[0][s.H[0] * (r.nAct - 1) + h];
      int betNode = r.first + r.nAct - 1; double call = 0;
      for (int h = 0; h < s.hs[1].m; h++) call += v.sigma[betNode][s.H[1] + h] / s.hs[1].m;
      CHECK(std::fabs(ev - want) < 0.003 && std::fabs(call - 1 / (1 + b)) < 0.02 && std::fabs(air - 3 * b / (1 + b)) < 0.06 && nuts > 2.97,
            "River polar b=%.1f: EV %.4f (soll %.4f), Call %.3f (soll %.3f), Bluffs %.2f (soll %.2f), Nuts %.2f/3, Expl %.5f",
            double(b), ev, want, call, 1 / (1 + b), air, 3 * b / (1 + b), nuts, e);
    }
  }

  auto spot = [](const char *board, bool f32, bool iso, const char *sz) {
    HuConfig c;
    c.board = parseCards(board);
    c.range[0] = parseRange("22+,A2s+,K9s+,Q9s+,J9s+,T8s+,97s+,86s+,75s+,64s+,54s,ATo+,KTo+,QTo+,JTo");
    c.range[1] = parseRange("55+,A2s+,K5s+,Q8s+,J8s+,T8s+,97s+,87s,76s,65s,A8o+,KTo+,QTo+,JTo");
    c.tree.pot = 6; c.tree.stack = 97;
    for (int s = 0; s < 3; s++) for (int p = 0; p < 2; p++) { c.tree.sizes[s][p].bet = parseSizes(sz); c.tree.sizes[s][p].raise = parseSizes("60"); }
    c.compress = !f32; c.useIso = iso;
    return c;
  };
  { // Turn: Summe der EVs = Pot, 16 Bit gegen 32 Bit, mit und ohne Farbsymmetrie
    double evs[3];
    int k = 0;
    for (auto [f32, iso] : {std::pair{true, true}, {false, true}, {false, false}}) {
      HuSolver s(spot("Ks7h2s4d", f32, iso, "70"));
      double t0 = nowSeconds();
      for (int i = 0; i < 300; i++) s.iterate(pool);
      double dt = nowSeconds() - t0;
      HuSolver::StreetView v; s.viewStreet(0, 0, s.hs[0].w.data(), s.hs[1].w.data(), pool, v);
      double a = rootEV(s, 0, pool, v), b = rootEV(s, 1, pool, v), e = s.exploitability(pool);
      evs[k++] = a;
      CHECK(std::fabs(a + b - 6) < 1e-3 && e < 0.012, "Turn %s %s: EV %.4f + %.4f = %.4f, Expl %.4f%% vom Pot, %d Boards, %.1f MB, %.2f s", f32 ? "f32" : "i16", iso ? "iso" : "voll", a, b, a + b, e / 6 * 100, s.numBoards[2], s.memoryNeeded() / 1e6, dt);
    }
    CHECK(std::fabs(evs[0] - evs[1]) < 0.01 && std::fabs(evs[1] - evs[2]) < 0.01, "gleiche EVs: %.4f %.4f %.4f", evs[0], evs[1], evs[2]);
  }
  { // Flop
    HuSolver s(spot("Ks7h2s", false, true, "70"));
    printf("     Flop-Baum: %zu Straßenbäume, %zu Boards, %.0f MB, Hände %d/%d\n", s.bt.trees.size(), s.boards.size(), s.memoryNeeded() / 1e6, s.hs[0].m, s.hs[1].m);
    double t0 = nowSeconds();
    s.iterate(pool);
    printf("     Aufbau + erste Iteration %.2f s\n", nowSeconds() - t0);
    t0 = nowSeconds();
    for (int i = 1; i <= 200; i++) {
      s.iterate(pool);
      if (i % 20 == 0) { double t = nowSeconds() - t0; double e = s.exploitability(pool); printf("     Iteration %3d: Expl %.3f%% vom Pot, %.2f s\n", i, e / 6 * 100, t); t0 += nowSeconds() - t0 - t; if (e / 6 < 0.002) break; }
    }
  }
  printf(fails ? "%d FEHLER\n" : "ALLES OK\n", fails);
  return fails;
}
