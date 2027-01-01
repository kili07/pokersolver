// Zählt alle 133.784.560 Sieben-Karten-Hände und vergleicht mit den bekannten Anzahlen.
#include "../src/eval.hpp"
#include <chrono>
using namespace ps;
int main() {
  long cnt[9] = {};
  auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(dynamic) reduction(+ : cnt)
  for (int a = 0; a < 46; a++) {
    uint64_t ma = cardBit(a);
    for (int b = a + 1; b < 47; b++) { uint64_t mb = ma | cardBit(b);
    for (int c = b + 1; c < 48; c++) { uint64_t mc = mb | cardBit(c);
    for (int d = c + 1; d < 49; d++) { uint64_t md = mc | cardBit(d);
    for (int e = d + 1; e < 50; e++) { uint64_t me = md | cardBit(e);
    for (int f = e + 1; f < 51; f++) { uint64_t mf = me | cardBit(f);
    for (int g = f + 1; g < 52; g++) cnt[categoryOf(evalMask(mf | cardBit(g)))]++;
    }}}}}
  }
  double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  const long want[9] = {23294460, 58627800, 31433400, 6461620, 6180020, 4047644, 3473184, 224848, 41584};
  bool ok = true;
  for (int i = 0; i < 9; i++) {
    printf("%-15s %10ld %s\n", categoryName(i), cnt[i], cnt[i] == want[i] ? "ok" : "FALSCH");
    ok &= cnt[i] == want[i];
  }
  // Reihenfolge: ein paar feste Vergleiche
  auto ev = [](const char *s) { auto v = parseCards(s); return evalMask(maskOf(v.data(), int(v.size()))); };
  struct { const char *hi, *lo; } P[] = {
      {"AhKhQhJhTh2c3d", "KhQhJhTh9h2c3d"}, {"AcAdAhAsKc2d3h", "AcAdAhAsQc2d3h"},
      {"AcAdAhKcKd2d3h", "KcKdKhAcAd2d3h"}, {"2h3h4h5h7hAcKd", "AcKdQhJsTc2d3h"},
      {"6c5d4h3s2cAdKh", "Ac2d3h4s5cKdQh"}, {"AcAdKhKs2c3d4h", "AcAdQhQsKcJd2h"},
      {"AcAdKhQs9c3d4h", "AcAdKhQs8c3d4h"}, {"QcQdQh2s2c3d3h", "JcJdJhAsAcKdKh"}};
  for (auto &p : P) { bool g = ev(p.hi) > ev(p.lo); ok &= g; if (!g) printf("Ordnung falsch: %s > %s\n", p.hi, p.lo); }
  ok &= ev("AcKdQhJs9c2d3h") == ev("AdKcQsJh9h3c2d");
  printf("%s, %.2f s\n", ok ? "ALLES OK" : "FEHLER", dt);
  return ok ? 0 : 1;
}
