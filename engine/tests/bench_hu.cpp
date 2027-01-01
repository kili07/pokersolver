// Tempo-Messung: bench_hu [board] [einsatz] [raise] [iterationen] [threads] [f32]
#include "../src/hu.hpp"
#include "../src/platform.hpp"
using namespace ps;
int main(int argc, char **argv) {
  selectKernels();
  auto arg = [&](int i, const char *d) { return std::string(argc > i ? argv[i] : d); };
  HuConfig c;
  c.board = parseCards(arg(1, "Ks7h2s"));
  c.range[0] = parseRange("22+,A2s+,K9s+,Q9s+,J9s+,T8s+,97s+,86s+,75s+,64s+,54s,ATo+,KTo+,QTo+,JTo");
  c.range[1] = parseRange("55+,A2s+,K5s+,Q8s+,J8s+,T8s+,97s+,87s,76s,65s,A8o+,KTo+,QTo+,JTo");
  c.tree.pot = 6; c.tree.stack = 97;
  for (int s = 0; s < 3; s++) for (int p = 0; p < 2; p++) { c.tree.sizes[s][p].bet = parseSizes(arg(2, "70")); c.tree.sizes[s][p].raise = parseSizes(arg(3, "60")); }
  c.compress = arg(6, "") != "f32";
  int it = std::stoi(arg(4, "100")); Pool pool(std::stoi(arg(5, std::to_string(cpuThreads()).c_str())));
  HuSolver s(c);
  printf("%zu MB, %zu Bäume, %d Threads\n", s.memoryNeeded() >> 20, s.bt.trees.size(), pool.size());
  s.iterate(pool);
  double t0 = nowSeconds();
  for (int i = 1; i < it; i++) s.iterate(pool);
  double dt = nowSeconds() - t0;
  printf("%.1f ms je Iteration, Expl %.3f%%\n", dt / (it - 1) * 1000, s.exploitability(pool) / 6 * 100);
}
