// Wird auf x86 mit -mavx2 -mfma übersetzt, auf ARM bleibt die Datei leer.
#if defined(__x86_64__)
#define KNS k_avx2
#define KNAME "AVX2"
#include "kernels.inc"
#endif
