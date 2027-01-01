#define KNS k_base
#define KNAME "Basis"
#include "kernels.inc"
#include "platform.hpp"

namespace ps {
#if defined(__x86_64__)
namespace k_avx2 { extern const Kernels table; }
#endif
const Kernels *K = &k_base::table;
void selectKernels(bool allowAvx2) {
  K = &k_base::table;
#if defined(__x86_64__)
  if (allowAvx2 && cpuHasAvx2()) K = &k_avx2::table;
#endif
  (void)allowAvx2;
}
} // namespace ps
