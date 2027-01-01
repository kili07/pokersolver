#include "preflop_model.hpp"

namespace ps {

static const float EDGE[3][PM_FEATURES] = {
#include "postflop_model.inc"
};
static const float THREE[M3_FEATURES] = {
#include "multiway_model.inc"
};

void postflopTerms(int role, double spr, double *w) {
  const double z = pmDepth(spr);
  const float *e = EDGE[role];
  for (int i = 0; i < PM_TERMS; i++) w[i] = e[i] + z * (e[PM_TERMS + i] + z * double(e[2 * PM_TERMS + i]));
}

const float *multiwayCoef() { return THREE; }

uint32_t modelId() {
  uint32_t h = 2166136261u;
  auto add = [&](const void *p, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ static_cast<const uint8_t *>(p)[i]) * 16777619u; };
  add(EDGE, sizeof EDGE); add(THREE, sizeof THREE);
  return h;
}

double equityThree(int cls, double e1, double e2) {
  double f[M3_FEATURES];
  m3Features(cls, e1, e2, f);
  double z = 0;
  for (int i = 0; i < M3_FEATURES; i++) z += double(THREE[i]) * f[i];
  return 1 / (1 + std::exp(-z));
}

} // namespace ps
