// Wird von kernels_base.cpp und kernels_avx2.cpp eingebunden (KNS = Namensraum).
// Nur Vektor-Erweiterungen von GCC/Clang, dadurch läuft es auch auf ARM.
// Bewusst keine Standardbibliothek: sonst könnten Funktionen mit AVX2-Code
// beim Linken in den Teil für ältere Prozessoren geraten.
#include "kernels.hpp"

namespace ps {
namespace KNS {

typedef float vf __attribute__((vector_size(32), aligned(4), may_alias));
typedef int32_t vi __attribute__((vector_size(32), aligned(4), may_alias));
typedef int16_t vs __attribute__((vector_size(16), aligned(2), may_alias));
typedef uint16_t vus __attribute__((vector_size(16), aligned(2), may_alias));
typedef int8_t vb __attribute__((vector_size(8), aligned(1), may_alias));
typedef int16_t vs16 __attribute__((vector_size(32), aligned(2), may_alias));
typedef int8_t vb16 __attribute__((vector_size(16), aligned(1), may_alias));

#define INL static inline __attribute__((always_inline))

INL vf ld(const float *p) { return *reinterpret_cast<const vf *>(p); }
INL void st(float *p, vf v) { *reinterpret_cast<vf *>(p) = v; }
INL vf splat(float x) { return vf{x, x, x, x, x, x, x, x}; }
INL vf sel(vi m, vf a, vf b) { return (vf)((m & (vi)a) | (~m & (vi)b)); }
INL vf vmax(vf a, vf b) { return a > b ? a : b; }
INL vf vabs(vf a) { return (vf)((vi)a & 0x7fffffff); }
INL float hsum(vf v) { float s = 0; for (int i = 0; i < 8; i++) s += v[i]; return s; }
INL float hmax(vf v) { float m = v[0]; for (int i = 1; i < 8; i++) if (v[i] > m) m = v[i]; return m; }
INL vf i16f(const int16_t *p) {
  return __builtin_convertvector(__builtin_convertvector(*reinterpret_cast<const vs *>(p), vi), vf);
}
INL vf u16f(const uint16_t *p) {
  return __builtin_convertvector(__builtin_convertvector(*reinterpret_cast<const vus *>(p), vi), vf);
}
INL vf i8f(const int8_t *p) {
  return __builtin_convertvector(__builtin_convertvector(*reinterpret_cast<const vb *>(p), vi), vf);
}
// Rundet zur nächsten ganzen Zahl (|x| < 2^22).
INL vi roundi(vf x) {
  const vf magic = splat(12582912.0f);
  vf y = x + magic;
#if defined(__clang__) || defined(__GNUC__)
  __asm__ __volatile__("" : : : "memory"); // hält den Compiler davon ab, die Konstante wegzukürzen
#endif
  return (vi)y - (vi)magic;
}

static void match16(const int16_t *r, int A, int H, float *sig) {
  const vf u = splat(1.0f / float(A));
  for (int h = 0; h < H; h += 8) {
    vf sum = splat(0);
    for (int a = 0; a < A; a++) {
      vs x = *reinterpret_cast<const vs *>(r + a * H + h);
      x = x & (x > 0);
      vf f = __builtin_convertvector(__builtin_convertvector(x, vi), vf);
      st(sig + a * H + h, f);
      sum += f;
    }
    vi ok = sum > 0;
    vf inv = splat(1) / sel(ok, sum, splat(1));
    for (int a = 0; a < A; a++) st(sig + a * H + h, sel(ok, ld(sig + a * H + h) * inv, u));
  }
}

static void match32(const float *r, int A, int H, float *sig) {
  const vf u = splat(1.0f / float(A));
  for (int h = 0; h < H; h += 8) {
    vf sum = splat(0);
    for (int a = 0; a < A; a++) {
      vf f = vmax(ld(r + a * H + h), splat(0));
      st(sig + a * H + h, f);
      sum += f;
    }
    vi ok = sum > 0;
    vf inv = splat(1) / sel(ok, sum, splat(1));
    for (int a = 0; a < A; a++) st(sig + a * H + h, sel(ok, ld(sig + a * H + h) * inv, u));
  }
}

static void norm16(const uint16_t *s, int A, int H, float *sig) {
  const vf u = splat(1.0f / float(A));
  for (int h = 0; h < H; h += 8) {
    vf sum = splat(0);
    for (int a = 0; a < A; a++) {
      vf f = u16f(s + a * H + h);
      st(sig + a * H + h, f);
      sum += f;
    }
    vi ok = sum > 0;
    vf inv = splat(1) / sel(ok, sum, splat(1));
    for (int a = 0; a < A; a++) st(sig + a * H + h, sel(ok, ld(sig + a * H + h) * inv, u));
  }
}

static void norm32(const float *s, int A, int H, float *sig) { match32(s, A, H, sig); }

static void update16(int16_t *r, float *rs, uint16_t *s, float *ss, const float *sig,
                     const float *const *cfv, float *v, float *tmp, int A, int H,
                     float alpha, float beta, float gamma, const float *own) {
  for (int h = 0; h < H; h += 8) {
    vf x = splat(0);
    for (int a = 0; a < A; a++) x += ld(sig + a * H + h) * ld(cfv[a] + h);
    st(v + h, x);
  }
  // Regrets
  const vf kp = splat(*rs * alpha), kn = splat(*rs * beta);
  vf mx = splat(0);
  for (int a = 0; a < A; a++) {
    const int16_t *ra = r + a * H;
    const float *c = cfv[a];
    float *t = tmp + a * H;
    for (int h = 0; h < H; h += 8) {
      vf o = i16f(ra + h);
      vf n = o * sel(o > 0, kp, kn) + (ld(c + h) - ld(v + h));
      mx = vmax(mx, vabs(n));
      st(t + h, n);
    }
  }
  float m = hmax(mx);
  if (m < 1e-30f) m = 1e-30f;
  *rs = m / 32767.0f;
  vf q = splat(32767.0f / m);
  for (int i = 0; i < A * H; i += 8)
    *reinterpret_cast<vs *>(r + i) = __builtin_convertvector(roundi(ld(tmp + i) * q), vs);
  // Strategiesumme
  const vf g = splat(*ss * gamma);
  mx = splat(0);
  for (int a = 0; a < A; a++) {
    const uint16_t *sa = s + a * H;
    const float *ga = sig + a * H;
    float *t = tmp + a * H;
    for (int h = 0; h < H; h += 8) {
      vf x = ld(ga + h);
      if (own) x *= ld(own + h);
      vf n = u16f(sa + h) * g + x;
      mx = vmax(mx, n);
      st(t + h, n);
    }
  }
  m = hmax(mx);
  if (m < 1e-30f) m = 1e-30f;
  *ss = m / 65535.0f;
  q = splat(65535.0f / m);
  for (int i = 0; i < A * H; i += 8)
    *reinterpret_cast<vus *>(s + i) = __builtin_convertvector(roundi(ld(tmp + i) * q), vus);
}

static void update32(float *r, float *s, const float *sig, const float *const *cfv, float *v,
                     int A, int H, float alpha, float beta, float gamma, const float *own) {
  for (int h = 0; h < H; h += 8) {
    vf x = splat(0);
    for (int a = 0; a < A; a++) x += ld(sig + a * H + h) * ld(cfv[a] + h);
    st(v + h, x);
  }
  const vf kp = splat(alpha), kn = splat(beta), g = splat(gamma);
  for (int a = 0; a < A; a++) {
    float *ra = r + a * H, *sa = s + a * H;
    const float *c = cfv[a], *ga = sig + a * H;
    for (int h = 0; h < H; h += 8) {
      vf o = ld(ra + h);
      st(ra + h, o * sel(o > 0, kp, kn) + (ld(c + h) - ld(v + h)));
      vf x = ld(ga + h);
      if (own) x *= ld(own + h);
      st(sa + h, ld(sa + h) * g + x);
    }
  }
}

static void mix(const float *sig, const float *const *cfv, float *v, int A, int H) {
  for (int h = 0; h < H; h += 8) {
    vf x = splat(0);
    for (int a = 0; a < A; a++) x += ld(sig + a * H + h) * ld(cfv[a] + h);
    st(v + h, x);
  }
}
static void maxOf(const float *const *cfv, float *v, int A, int H) {
  for (int h = 0; h < H; h += 8) {
    vf x = ld(cfv[0] + h);
    for (int a = 1; a < A; a++) x = vmax(x, ld(cfv[a] + h));
    st(v + h, x);
  }
}
static void mul(const float *a, const float *b, float *out, int H) {
  for (int h = 0; h < H; h += 8) st(out + h, ld(a + h) * ld(b + h));
}
static void add(float *a, const float *b, int H) {
  for (int h = 0; h < H; h += 8) st(a + h, ld(a + h) + ld(b + h));
}
static void axpy(float *out, const float *x, float k, int H) {
  const vf kk = splat(k);
  for (int h = 0; h < H; h += 8) st(out + h, ld(out + h) + kk * ld(x + h));
}
static void lin2(float *out, const float *a, float ka, const float *b, float kb, int H) {
  const vf x = splat(ka), y = splat(kb);
  for (int h = 0; h < H; h += 8) st(out + h, x * ld(a + h) + y * ld(b + h));
}

// 8 Spaltenvektoren zu Zeilen drehen: rows[h*8 + k] = cols[k][h]
INL void transposeBlock(vf r[8]) {
  vf t0 = __builtin_shufflevector(r[0], r[1], 0, 8, 1, 9, 4, 12, 5, 13);
  vf t1 = __builtin_shufflevector(r[0], r[1], 2, 10, 3, 11, 6, 14, 7, 15);
  vf t2 = __builtin_shufflevector(r[2], r[3], 0, 8, 1, 9, 4, 12, 5, 13);
  vf t3 = __builtin_shufflevector(r[2], r[3], 2, 10, 3, 11, 6, 14, 7, 15);
  vf t4 = __builtin_shufflevector(r[4], r[5], 0, 8, 1, 9, 4, 12, 5, 13);
  vf t5 = __builtin_shufflevector(r[4], r[5], 2, 10, 3, 11, 6, 14, 7, 15);
  vf t6 = __builtin_shufflevector(r[6], r[7], 0, 8, 1, 9, 4, 12, 5, 13);
  vf t7 = __builtin_shufflevector(r[6], r[7], 2, 10, 3, 11, 6, 14, 7, 15);
  vf u0 = __builtin_shufflevector(t0, t2, 0, 1, 8, 9, 4, 5, 12, 13);
  vf u1 = __builtin_shufflevector(t0, t2, 2, 3, 10, 11, 6, 7, 14, 15);
  vf u2 = __builtin_shufflevector(t1, t3, 0, 1, 8, 9, 4, 5, 12, 13);
  vf u3 = __builtin_shufflevector(t1, t3, 2, 3, 10, 11, 6, 7, 14, 15);
  vf u4 = __builtin_shufflevector(t4, t6, 0, 1, 8, 9, 4, 5, 12, 13);
  vf u5 = __builtin_shufflevector(t4, t6, 2, 3, 10, 11, 6, 7, 14, 15);
  vf u6 = __builtin_shufflevector(t5, t7, 0, 1, 8, 9, 4, 5, 12, 13);
  vf u7 = __builtin_shufflevector(t5, t7, 2, 3, 10, 11, 6, 7, 14, 15);
  r[0] = __builtin_shufflevector(u0, u4, 0, 1, 2, 3, 8, 9, 10, 11);
  r[1] = __builtin_shufflevector(u1, u5, 0, 1, 2, 3, 8, 9, 10, 11);
  r[2] = __builtin_shufflevector(u2, u6, 0, 1, 2, 3, 8, 9, 10, 11);
  r[3] = __builtin_shufflevector(u3, u7, 0, 1, 2, 3, 8, 9, 10, 11);
  r[4] = __builtin_shufflevector(u0, u4, 4, 5, 6, 7, 12, 13, 14, 15);
  r[5] = __builtin_shufflevector(u1, u5, 4, 5, 6, 7, 12, 13, 14, 15);
  r[6] = __builtin_shufflevector(u2, u6, 4, 5, 6, 7, 12, 13, 14, 15);
  r[7] = __builtin_shufflevector(u3, u7, 4, 5, 6, 7, 12, 13, 14, 15);
}
INL void toRows(const float *const *cols, int lanes, int H, vf *rows) {
  for (int h = 0; h < H; h += 8) {
    vf r[8];
    for (int k = 0; k < 8; k++) r[k] = k < lanes ? ld(cols[k] + h) : splat(0);
    transposeBlock(r);
    for (int k = 0; k < 8; k++) rows[h + k] = r[k];
  }
}
INL void toCols(const vf *rows, int lanes, int H, float *const *cols) {
  for (int h = 0; h < H; h += 8) {
    vf r[8];
    for (int k = 0; k < 8; k++) r[k] = rows[h + k];
    transposeBlock(r);
    for (int k = 0; k < lanes; k++) st(cols[k] + h, r[k]);
  }
}

// work braucht Platz für (Hgegner + 8 + 2*Heigen) * 8 Zahlen.
static void showdown(const float *const *reach, int lanes, const SideOrder &opp, const SideCards &oc,
                     const SideOrder &me, const SideCards &mc, const int16_t *same,
                     float *const *S, float *const *All, float *work) {
  vf *R = reinterpret_cast<vf *>(work);
  vf *Sr = R + oc.n + 8, *Ar = Sr + mc.n;
  toRows(reach, lanes, oc.n, R);
  R[oc.n] = splat(0); // Zeile für "Gegner kann diese Hand nicht haben"
  for (int h = 0; h < mc.n; h++) { Sr[h] = splat(0); Ar[h] = splat(0); }
  vf cs[52];
  for (int c = 0; c < 52; c++) cs[c] = splat(0);
  vf tot = splat(0);
  int i = 0, j = 0;
  const int no = opp.n, np = me.n;
  while (j < np) {
    const uint16_t rk = me.rank[j];
    while (i < no && opp.rank[i] < rk) {
      int h = opp.idx[i++];
      vf w = R[h];
      tot += w; cs[oc.c1[h]] += w; cs[oc.c2[h]] += w;
    }
    int j2 = j;
    for (; j2 < np && me.rank[j2] == rk; j2++) {
      int h = me.idx[j2];
      Sr[h] = tot - cs[mc.c1[h]] - cs[mc.c2[h]];
    }
    if (i < no && opp.rank[i] == rk) {
      do {
        int h = opp.idx[i++];
        vf w = R[h];
        tot += w; cs[oc.c1[h]] += w; cs[oc.c2[h]] += w;
      } while (i < no && opp.rank[i] == rk);
      for (int k = j; k < j2; k++) {
        int h = me.idx[k];
        Sr[h] += tot - cs[mc.c1[h]] - cs[mc.c2[h]] + R[same[h]];
      }
    } else {
      for (int k = j; k < j2; k++) Sr[me.idx[k]] *= splat(2);
    }
    j = j2;
  }
  while (i < no) {
    int h = opp.idx[i++];
    vf w = R[h];
    tot += w; cs[oc.c1[h]] += w; cs[oc.c2[h]] += w;
  }
  for (int k = 0; k < np; k++) {
    int h = me.idx[k];
    Ar[h] = tot - cs[mc.c1[h]] - cs[mc.c2[h]] + R[same[h]];
  }
  toCols(Sr, lanes, mc.n, S);
  toCols(Ar, lanes, mc.n, All);
}

static void blockers(const float *const *reach, int lanes, const SideCards &oc, const SideCards &mc,
                     const int16_t *same, float *const *All, float *work) {
  vf *R = reinterpret_cast<vf *>(work);
  vf *Ar = R + oc.n + 8;
  toRows(reach, lanes, oc.n, R);
  R[oc.n] = splat(0);
  vf cs[52];
  for (int c = 0; c < 52; c++) cs[c] = splat(0);
  vf tot = splat(0);
  for (int h = 0; h < oc.m; h++) {
    vf w = R[h];
    tot += w; cs[oc.c1[h]] += w; cs[oc.c2[h]] += w;
  }
  for (int h = 0; h < mc.m; h++) Ar[h] = tot - cs[mc.c1[h]] - cs[mc.c2[h]] + R[same[h]];
  for (int h = mc.m; h < mc.n; h++) Ar[h] = splat(0);
  toCols(Ar, lanes, mc.n, All);
}

static void matvec8(const int8_t *M, int rows, int cols, const float *x, float *y) {
  for (int i = 0; i < rows; i++) {
    const int8_t *m = M + size_t(i) * cols;
    vf a = splat(0), b = splat(0);
    int j = 0;
    for (; j + 16 <= cols; j += 16) { a += i8f(m + j) * ld(x + j); b += i8f(m + j + 8) * ld(x + j + 8); }
    for (; j < cols; j += 8) a += i8f(m + j) * ld(x + j);
    y[i] = hsum(a + b);
  }
}
static void matvec8t(const int8_t *M, int rows, int cols, const float *x, float *y) {
  for (int j = 0; j < cols; j += 8) st(y + j, splat(0));
  for (int i = 0; i < rows; i++) {
    if (x[i] == 0) continue;
    const int8_t *m = M + size_t(i) * cols;
    const vf k = splat(-x[i]);
    for (int j = 0; j < cols; j += 8) st(y + j, ld(y + j) + k * i8f(m + j));
  }
}
static void matvec16(const int16_t *M, int rows, int cols, const float *x, float *y) {
  for (int i = 0; i < rows; i++) {
    const int16_t *m = M + size_t(i) * cols;
    vf a = splat(0), b = splat(0);
    int j = 0;
    for (; j + 16 <= cols; j += 16) { a += i16f(m + j) * ld(x + j); b += i16f(m + j + 8) * ld(x + j + 8); }
    for (; j < cols; j += 8) a += i16f(m + j) * ld(x + j);
    y[i] = hsum(a + b);
  }
}
static void matvec16t(const int16_t *M, int rows, int cols, const float *x, float *y) {
  for (int j = 0; j < cols; j += 8) st(y + j, splat(0));
  for (int i = 0; i < rows; i++) {
    if (x[i] == 0) continue;
    const int16_t *m = M + size_t(i) * cols;
    const vf k = splat(-x[i]);
    for (int j = 0; j < cols; j += 8) st(y + j, ld(y + j) + k * i16f(m + j));
  }
}
template <int L> static void stripsOf(const float *M, int cols, int n, const float *const *in, float *const *out) {
  for (int s = 0; s < n; s++) {
    vf a[L], b[L];
    for (int l = 0; l < L; l++) a[l] = b[l] = splat(0);
    const float *m = M + size_t(s) * cols * 16;
    for (int j = 0; j < cols; j++, m += 16) {
      const vf x = ld(m), y = ld(m + 8);
      for (int l = 0; l < L; l++) { const vf k = splat(in[l][j]); a[l] += x * k; b[l] += y * k; }
    }
    for (int l = 0; l < L; l++) { st(out[l] + s * 16, a[l]); st(out[l] + s * 16 + 8, b[l]); }
  }
}
static void strips(const float *M, int cols, int n, const float *const *in, float *const *out, int k) {
  for (; k >= 6; k -= 6, in += 6, out += 6) stripsOf<6>(M, cols, n, in, out);
  for (; k >= 2; k -= 2, in += 2, out += 2) stripsOf<2>(M, cols, n, in, out);
  if (k) stripsOf<1>(M, cols, n, in, out);
}

static void pairs8(int8_t *M, const int16_t *ra, int rows, const int16_t *rb, int cols) {
  for (int i = 0; i < rows; i++) {
    const int16_t a = ra[i];
    if (a < 0) continue;
    int8_t *m = M + size_t(i) * cols;
    vs va = {a, a, a, a, a, a, a, a};
    for (int j = 0; j < cols; j += 8) {
      vs b = *reinterpret_cast<const vs *>(rb + j);
      vs d = ((va < b) - (va > b)) & (b >= 0);
      vb *p = reinterpret_cast<vb *>(m + j);
      *p = *p + __builtin_convertvector(d, vb);
    }
  }
}
static void pairs16(int16_t *M, const int16_t *ra, int rows, const int16_t *rb, int cols) {
  for (int i = 0; i < rows; i++) {
    const int16_t a = ra[i];
    if (a < 0) continue;
    int16_t *m = M + size_t(i) * cols;
    vs va = {a, a, a, a, a, a, a, a};
    for (int j = 0; j < cols; j += 8) {
      vs b = *reinterpret_cast<const vs *>(rb + j);
      vs *p = reinterpret_cast<vs *>(m + j);
      *p = *p + (((va < b) - (va > b)) & (b >= 0));
    }
  }
}

// ---- Schnell-Solver -------------------------------------------------------
INL const vf *rowsOf(const float *p) { return reinterpret_cast<const vf *>(p); }

struct QMemo { const vf *R; vf *S, *A; };
struct QFrame {
  const QEnv *E;
  const QTemplate *T;
  int level, m, me; // me: Sitz des rechnenden Spielers
  const int8_t *pl;
  const QLanes *L;
  const QStore *st;
  vf bet[QMAXP]; // Einsatz, wenn dieser Sitz setzt
  vi can[QMAXP]; // darf setzen
  float *wt;     // Gewicht der eigenen Hände, 0 = durch die neuen Karten unmöglich
  vf *top;       // nächster freier Platz im Arbeitsspeicher
  QMemo memo[64];
  int nMemo;
};

INL vf *grab(QFrame &F, int rows) { vf *p = F.top; F.top += rows; return p; }

// Gegnermasse (A) und 2*Sieg + Gleichstand (S) für alle eigenen Hände
static void qsweep(const QEnv &E, int q, const vf *R, vf *S, vf *A) {
  const int p = E.p;
  const uint8_t *o1 = E.c1[q], *o2 = E.c2[q], *m1 = E.c1[p], *m2 = E.c2[p];
  const int16_t *same = E.same[q];
  vf cs[52];
  for (int c = 0; c < 52; c++) cs[c] = splat(0);
  vf tot = splat(0);
  if (!S) {
    for (int h = 0; h < E.M[q]; h++) { vf w = R[h]; tot += w; cs[o1[h]] += w; cs[o2[h]] += w; }
    for (int h = 0; h < E.M[p]; h++) A[h] = tot - cs[m1[h]] - cs[m2[h]] + R[same[h]];
    return;
  }
  const SideOrder &oo = E.order[q], &po = E.order[p];
  for (int h = 0; h < E.M[p]; h++) S[h] = splat(0);
  int i = 0, j = 0;
  const int no = oo.n, np = po.n;
  while (j < np) {
    const uint16_t rk = po.rank[j];
    while (i < no && oo.rank[i] < rk) {
      int h = oo.idx[i++]; vf w = R[h];
      tot += w; cs[o1[h]] += w; cs[o2[h]] += w;
    }
    int j2 = j;
    for (; j2 < np && po.rank[j2] == rk; j2++) { int h = po.idx[j2]; S[h] = tot - cs[m1[h]] - cs[m2[h]]; }
    if (i < no && oo.rank[i] == rk) {
      do {
        int h = oo.idx[i++]; vf w = R[h];
        tot += w; cs[o1[h]] += w; cs[o2[h]] += w;
      } while (i < no && oo.rank[i] == rk);
      for (int k = j; k < j2; k++) { int h = po.idx[k]; S[h] += tot - cs[m1[h]] - cs[m2[h]] + R[same[h]]; }
    } else for (int k = j; k < j2; k++) S[po.idx[k]] *= splat(2);
    j = j2;
  }
  while (i < no) { int h = oo.idx[i++]; vf w = R[h]; tot += w; cs[o1[h]] += w; cs[o2[h]] += w; }
  for (int h = 0; h < E.M[p]; h++) A[h] = splat(0);
  for (int k = 0; k < np; k++) { int h = po.idx[k]; A[h] = tot - cs[m1[h]] - cs[m2[h]] + R[same[h]]; }
}

static const QMemo &qmass(QFrame &F, int seat, const vf *R, bool wantS) {
  for (int k = 0; k < F.nMemo; k++)
    if (F.memo[k].R == R) {
      if (wantS && !F.memo[k].S) { F.memo[k].S = grab(F, F.E->H[F.E->p]); qsweep(*F.E, F.pl[seat], R, F.memo[k].S, F.memo[k].A); }
      return F.memo[k];
    }
  int k = F.nMemo < 64 ? F.nMemo++ : 63;
  F.memo[k].R = R;
  F.memo[k].A = grab(F, F.E->H[F.E->p]);
  F.memo[k].S = wantS ? grab(F, F.E->H[F.E->p]) : nullptr;
  qsweep(*F.E, F.pl[seat], R, F.memo[k].S, F.memo[k].A);
  return F.memo[k];
}

INL vf ld8(const float *p) { return ld(p); }

static void qstreet(const QEnv &E, int level, int m, const int8_t *players, const QLanes &L, const QStore &st,
                    const float *const *reach, const float *dead, float *out);
static void qframe(const QEnv &E, int level, int m, const int8_t *players, const QLanes &L, const QStore &st,
                   const vf *const *reach, const vf *dead, vf *out, vf *top);

static void qnode(QFrame &F, int i, const vf *const *R, const vf *D, vf *out) {
  const QEnv &E = *F.E;
  const QTNode &x = F.T->nodes[i];
  const int p = E.p, Mp = E.M[p], me = F.me;
  if (x.kind == 2) { // alle anderen haben gefoldet, der Setzer bekommt den Pot
    vf pot = ld8(F.L->pot);
    vf rk = splat(E.rake) * pot;
    if (E.rakeCap > 0) rk = rk < splat(E.rakeCap) ? rk : splat(E.rakeCap);
    vf net = pot - rk - ld8(F.L->put[p]);
    for (int h = 0; h < Mp; h++) out[h] = D[h] * net;
    return;
  }
  if (x.kind == 1) {
    // Einsätze verbuchen
    QLanes N;
    vf pot = ld8(F.L->pot);
    vf b = x.bettor >= 0 ? F.bet[x.bettor] : splat(0);
    vf paid[QMAXP];
    vf most = splat(0); // größter Beitrag eines anderen, für die Rückgabe
    for (int s = 0; s < F.m; s++) {
      paid[s] = splat(0);
      if (x.bettor < 0 || !(x.in >> s & 1)) continue;
      vf r = ld8(F.L->rem[F.pl[s]]);
      paid[s] = b < r ? b : r;
      if (s != x.bettor) most = vmax(most, paid[s]);
    }
    if (x.bettor >= 0) paid[x.bettor] = paid[x.bettor] < most ? paid[x.bettor] : most;
    int8_t npl[QMAXP]; const vf *NR[QMAXP]; int nm = 0;
    for (int s = 0; s < F.m; s++) {
      if (!(x.in >> s & 1)) continue;
      pot += paid[s];
      int q = F.pl[s];
      st(N.put[q], ld8(F.L->put[q]) + paid[s]);
      st(N.rem[q], ld8(F.L->rem[q]) - paid[s]);
      npl[nm] = int8_t(q); NR[nm] = R[s]; nm++;
    }
    st(N.pot, pot);
    if (F.level + 1 < E.levels) {
      qframe(E, F.level + 1, nm, npl, N, F.st->next[x.cont], NR, D, out, F.top);
      return;
    }
    vf rk = splat(E.rake) * pot;
    if (E.rakeCap > 0) rk = rk < splat(E.rakeCap) ? rk : splat(E.rakeCap);
    const vf win = (pot - rk) * splat(E.share[nm]), put = ld8(N.put[p]);
    // Produkt über alle Gegner: Siegmasse und Gesamtmasse
    const vf *Ss[QMAXP], *As[QMAXP]; int k = 0;
    for (int s = 0; s < F.m; s++) {
      if (s == me || !(x.in >> s & 1)) continue;
      const QMemo &q = qmass(F, s, R[s], true);
      Ss[k] = q.S; As[k] = q.A; k++;
    }
    if (k == 1) {
      const vf hw = splat(0.5f) * win;
      const vf *S = Ss[0], *A = As[0];
      if (D) for (int h = 0; h < Mp; h++) out[h] = D[h] * (hw * S[h] - put * A[h]);
      else for (int h = 0; h < Mp; h++) out[h] = hw * S[h] - put * A[h];
    } else {
      for (int h = 0; h < Mp; h++) {
        vf a = As[0][h], w = splat(0.5f) * Ss[0][h];
        for (int j = 1; j < k; j++) { a *= As[j][h]; w *= splat(0.5f) * Ss[j][h]; }
        vf v = win * w - put * a;
        out[h] = D ? D[h] * v : v;
      }
    }
    return;
  }
  // Aktion
  const int s = x.seat, q = F.pl[s], Kc = E.K[F.level];
  const uint8_t *bk = E.bucket[F.level][q];
  const bool facing = x.bettor >= 0;
  float *reg = F.st->reg + size_t(x.slot) * 2 * Kc * 8, *avg = F.st->avg + size_t(x.slot) * 2 * Kc * 8;
  vf s1[256]; // Anteil der Aktion 1 (Bet oder Call) je Klasse
  {
    const float *src = E.train ? reg : avg;
    for (int k = 0; k < Kc; k++) {
      vf a = vmax(ld(src + k * 8), splat(0)), b = vmax(ld(src + (Kc + k) * 8), splat(0));
      vf t = a + b; vi ok = t > 0;
      vf y = sel(ok, b / sel(ok, t, splat(1)), splat(0.5f));
      if (!facing) y = (vf)((vi)y & F.can[s]);
      s1[k] = y;
    }
  }
  if (s != me) {
    vf *R0 = grab(F, E.H[q] + 1), *R1 = grab(F, E.H[q] + 1);
    const vf *src = R[s];
    for (int h = 0; h < E.M[q]; h++) { vf w = src[h], y = w * s1[bk[h]]; R1[h] = y; R0[h] = w - y; }
    for (int h = E.M[q]; h <= E.H[q]; h++) R0[h] = R1[h] = splat(0);
    const vf *C[QMAXP];
    for (int k = 0; k < F.m; k++) C[k] = R[k];
    vf *c1 = grab(F, E.H[p]);
    if (facing) { // Aktion 0 ist Fold: die Masse wandert in D
      const QMemo &mo = qmass(F, s, R0, false);
      const vf *A = mo.A;
      vf *D2 = grab(F, E.H[p]);
      if (D) for (int h = 0; h < Mp; h++) D2[h] = D[h] * A[h]; else for (int h = 0; h < Mp; h++) D2[h] = A[h];
      C[s] = nullptr;
      qnode(F, x.kid[0], C, D2, out);
    } else {
      C[s] = R0;
      qnode(F, x.kid[0], C, D, out);
    }
    C[s] = R1;
    qnode(F, x.kid[1], C, D, c1);
    for (int h = 0; h < Mp; h++) out[h] += c1[h];
    return;
  }
  vf *c0 = grab(F, E.H[p]), *c1 = grab(F, E.H[p]);
  if (facing) { // eigener Fold: verloren ist, was schon im Pot liegt
    const vf put = -ld8(F.L->put[p]);
    bool first = true;
    for (int k = 0; k < F.m; k++) {
      if (k == me || !R[k]) continue;
      const vf *A = qmass(F, k, R[k], false).A;
      if (first) for (int h = 0; h < Mp; h++) c0[h] = put * A[h]; else for (int h = 0; h < Mp; h++) c0[h] *= A[h];
      first = false;
    }
    if (D) for (int h = 0; h < Mp; h++) c0[h] *= D[h];
  } else qnode(F, x.kid[0], R, D, c0);
  qnode(F, x.kid[1], R, D, c1);
  if (!E.train) {
    for (int h = 0; h < Mp; h++) { vf y = s1[bk[h]]; out[h] = c0[h] + y * (c1[h] - c0[h]); }
    return;
  }
  vf acc[256];
  for (int k = 0; k < Kc; k++) acc[k] = splat(0);
  const float *wt = F.wt;
  for (int h = 0; h < Mp; h++) {
    const int k = bk[h];
    vf d = c1[h] - c0[h];
    out[h] = c0[h] + s1[k] * d;
    acc[k] += splat(wt[h]) * d;
  }
  const vf rd = splat(E.regDisc), ad = splat(E.avgDisc), aa = splat(E.avgAdd);
  for (int k = 0; k < Kc; k++) {
    vf y = s1[k];
    float *r0 = reg + k * 8, *r1 = reg + (Kc + k) * 8, *a0 = avg + k * 8, *a1 = avg + (Kc + k) * 8;
    st(r0, ld(r0) * rd - y * acc[k]);
    st(r1, ld(r1) * rd + (splat(1) - y) * acc[k]);
    st(a0, ld(a0) * ad + aa * (splat(1) - y));
    st(a1, ld(a1) * ad + aa * y);
  }
}

static void qframe(const QEnv &E, int level, int m, const int8_t *players, const QLanes &L, const QStore &st,
                   const vf *const *reach, const vf *dead, vf *out, vf *top) {
  QFrame F;
  F.E = &E; F.T = &E.tmpl[m]; F.level = level; F.m = m; F.pl = players; F.L = &L; F.st = &st;
  F.top = top; F.nMemo = 0; F.me = 0;
  const vf pot = ld8(L.pot);
  const vf *R[QMAXP];
  for (int s = 0; s < m; s++) {
    const int q = players[s];
    // Größtmöglicher sinnvoller Einsatz: eigener Rest gegen den größten Rest der anderen
    vf mx = splat(0);
    for (int k = 0; k < m; k++) if (k != s) mx = vmax(mx, ld8(L.rem[players[k]]));
    vf r = ld8(L.rem[q]);
    vf eff = r < mx ? r : mx;
    vf b = splat(E.betFrac[level]) * pot;
    b = sel(eff - b < splat(E.forceAllin) * (pot + b + b), eff, b); // kleiner Rest: gleich All-in
    F.bet[s] = b;
    F.can[s] = (eff > splat(0.02f) * pot) & (b > 0);
    if (q == E.p) { F.me = s; R[s] = nullptr; continue; }
    // Hände mit der neuen Karte fallen weg
    vf *N = grab(F, E.H[q] + 1);
    const vf *src = reach[s];
    const vf co = splat(E.corr[level]);
    for (int h = 0; h < E.M[q]; h++) N[h] = src[h] * co;
    for (int h = E.M[q]; h <= E.H[q]; h++) N[h] = splat(0);
    const uint16_t *w = E.with[level][q];
    for (int k = 0; k < E.nWith[level][q]; k++) N[w[k]] = splat(0);
    R[s] = N;
  }
  // Eigene Hände, die eine Karte dieser Stichprobe enthalten, zählen nicht mit
  const int p = E.p;
  F.wt = nullptr;
  if (E.train) {
    F.wt = reinterpret_cast<float *>(grab(F, E.H[p] / 8 + 1));
    for (int h = 0; h < E.M[p]; h++) F.wt[h] = E.wt[h];
    for (int lv = 0; lv < E.levels; lv++) for (int k = 0; k < E.nWith[lv][p]; k++) F.wt[E.with[lv][p][k]] = 0;
  }
  qnode(F, 0, R, dead, out);
  for (int lv = level; lv < E.levels; lv++) for (int k = 0; k < E.nWith[lv][p]; k++) out[E.with[lv][p][k]] = splat(0);
}

static void qstreet(const QEnv &E, int level, int m, const int8_t *players, const QLanes &L, const QStore &st,
                    const float *const *reach, const float *dead, float *out) {
  const vf *R[QMAXP];
  for (int s = 0; s < m; s++) R[s] = reach[s] ? rowsOf(reach[s]) : nullptr;
  qframe(E, level, m, players, L, st, R, dead ? rowsOf(dead) : nullptr, reinterpret_cast<vf *>(out),
         reinterpret_cast<vf *>(E.pool));
}
// ---- Lernschritte auf Klassenebene ----------------------------------------
struct CMemo { const vf *R; vf *S; vf A; };
struct CFrame {
  const QTrain *E; const QTemplate *T; const QStore *st; const QLanes *L;
  int m, me; const int8_t *pl;
  vf bet[QMAXP]; vi can[QMAXP];
  vf *top;
  const float *wv;  // Gewicht der eigenen Hände je Wertklasse
  CMemo memo[32]; int nMemo;
};
INL vf csum(const vf *a, int K) { vf t = splat(0); for (int k = 0; k < K; k++) t += a[k]; return t; }

// Masse und Siegmasse (Gleichstand halb) einer Reichweite je Wertklasse
static const CMemo &cmass(CFrame &F, const vf *R) {
  for (int k = 0; k < F.nMemo; k++) if (F.memo[k].R == R) return F.memo[k];
  const int Kv = F.E->Kv, i = F.nMemo < 32 ? F.nMemo++ : 31;
  vf *S = F.top; F.top += Kv;
  vf t = splat(0); const vf hf = splat(0.5f);
  for (int v = 0; v < Kv; v++) { const vf w = R[v]; S[v] = t + hf * w; t += w; } // nur eine abhängige Addition je Schritt
  F.memo[i] = {R, S, t};
  return F.memo[i];
}
INL vf crake(const QTrain &E, vf pot) {
  vf r = splat(E.rake) * pot;
  if (E.rakeCap > 0) r = r < splat(E.rakeCap) ? r : splat(E.rakeCap);
  return pot - r;
}
// Anteil der Aktion 1 je Strategieklasse aus den Regrets
INL void cstrat(const float *reg, int Kc, bool facing, vi can, vf *s1) {
  const vf z = splat(0), one = splat(1), hf = splat(0.5f);
  for (int k = 0; k < Kc; k++) {
    vf a = vmax(ld(reg + k * 8), z), b = vmax(ld(reg + (Kc + k) * 8), z), t = a + b;
    vi ok = t > 0; vf y = sel(ok, b / sel(ok, t, one), hf);
    s1[k] = facing ? y : (vf)((vi)y & can);
  }
}
INL void cupdate(const QTrain &E, float *reg, float *avg, int Kc, const vf *s1, const vf *acc) {
  const vf rd = splat(E.regDisc), ad = splat(E.avgDisc), aa = splat(E.avgAdd), one = splat(1);
  for (int k = 0; k < Kc; k++) {
    const vf y = s1[k], z = one - y;
    float *r0 = reg + k * 8, *r1 = reg + (Kc + k) * 8, *a0 = avg + k * 8, *a1 = avg + (Kc + k) * 8;
    st(r0, ld(r0) * rd - y * acc[k]); st(r1, ld(r1) * rd + z * acc[k]);
    st(a0, ld(a0) * ad + aa * z); st(a1, ld(a1) * ad + aa * y);
  }
}
// Einsätze eines Ausgangs verbuchen: neue Pots, wer noch dabei ist
static int csettle(const CFrame &F, const QTNode &x, QLanes &N, int8_t *npl, int8_t *seat) {
  vf pot = ld(F.L->pot), b = x.bettor >= 0 ? F.bet[x.bettor] : splat(0), paid[QMAXP], most = splat(0);
  for (int s = 0; s < F.m; s++) {
    paid[s] = splat(0);
    if (x.bettor < 0 || !(x.in >> s & 1)) continue;
    vf r = ld(F.L->rem[F.pl[s]]);
    paid[s] = b < r ? b : r;
    if (s != x.bettor) most = vmax(most, paid[s]);
  }
  if (x.bettor >= 0) paid[x.bettor] = paid[x.bettor] < most ? paid[x.bettor] : most;
  int nm = 0;
  for (int s = 0; s < F.m; s++) {
    if (!(x.in >> s & 1)) continue;
    const int q = F.pl[s];
    pot += paid[s];
    st(N.put[q], ld(F.L->put[q]) + paid[s]); st(N.rem[q], ld(F.L->rem[q]) - paid[s]);
    npl[nm] = int8_t(q); seat[nm] = int8_t(s); nm++;
  }
  st(N.pot, pot);
  return nm;
}
static void cinit(CFrame &F, const QTrain &E, float frac, int m, const int8_t *pl, const QLanes &L, const QStore &st, vf *top) {
  F.E = &E; F.T = &E.tmpl[m]; F.st = &st; F.L = &L; F.m = m; F.pl = pl; F.top = top; F.nMemo = 0; F.me = 0;
  const vf pot = ld(L.pot);
  for (int s = 0; s < m; s++) {
    vf mx = splat(0);
    for (int k = 0; k < m; k++) if (k != s) mx = vmax(mx, ld(L.rem[pl[k]]));
    vf r = ld(L.rem[pl[s]]), eff = r < mx ? r : mx, b = splat(frac) * pot;
    b = sel(eff - b < splat(E.forceAllin) * (pot + b + b), eff, b);
    F.bet[s] = b; F.can[s] = (eff > splat(0.02f) * pot) & (b > 0);
    if (pl[s] == E.p) F.me = s;
  }
}

// Letzte Straße: Werte je Wertklasse. D = Masse der gefoldeten Gegner.
static void cnode(CFrame &F, int i, const vf *const *R, vf D, vf *out) {
  const QTrain &E = *F.E;
  const QTNode &x = F.T->nodes[i];
  const int Kv = E.Kv, me = F.me;
  if (x.kind == 2) {
    const vf v = D * (crake(E, ld(F.L->pot)) - ld(F.L->put[E.p]));
    for (int k = 0; k < Kv; k++) out[k] = v;
    return;
  }
  if (x.kind == 1) {
    QLanes N; int8_t npl[QMAXP], seat[QMAXP];
    const int nm = csettle(F, x, N, npl, seat);
    vf win = crake(E, ld(N.pot)) * D, lose = ld(N.put[E.p]) * D;
    const vf *Ss[QMAXP]; int k = 0;
    for (int a = 0; a < nm; a++) if (seat[a] != me) { const CMemo &q = cmass(F, R[seat[a]]); Ss[k++] = q.S; lose *= q.A; }
    if (k == 1) for (int v = 0; v < Kv; v++) out[v] = win * Ss[0][v] - lose;
    else for (int v = 0; v < Kv; v++) { vf w = win * Ss[0][v]; for (int j = 1; j < k; j++) w *= Ss[j][v]; out[v] = w - lose; }
    return;
  }
  vf *const top0 = F.top; const int memo0 = F.nMemo;
  const int s = x.seat, Kc = E.Kr;
  const uint8_t *sm = E.c[F.pl[s]].strat;
  const bool facing = x.bettor >= 0;
  float *reg = F.st->reg + size_t(x.slot) * 2 * Kc * 8;
  vf s1[256];
  cstrat(reg, Kc, facing, F.can[s], s1);
  if (s != me) {
    vf *R0 = F.top, *R1 = R0 + Kv, *c1 = R1 + Kv; F.top += 3 * Kv;
    const vf *src = R[s];
    for (int v = 0; v < Kv; v++) { vf w = src[v], y = w * s1[sm[v]]; R1[v] = y; R0[v] = w - y; }
    const vf *C[QMAXP]; for (int k = 0; k < F.m; k++) C[k] = R[k];
    if (facing) { C[s] = nullptr; cnode(F, x.kid[0], C, D * csum(R0, Kv), out); }
    else { C[s] = R0; cnode(F, x.kid[0], C, D, out); }
    C[s] = R1; cnode(F, x.kid[1], C, D, c1);
    for (int v = 0; v < Kv; v++) out[v] += c1[v];
  } else {
    vf *c0 = F.top, *c1 = c0 + Kv; F.top += 2 * Kv;
    if (facing) {
      vf v0 = -ld(F.L->put[E.p]) * D;
      for (int k = 0; k < F.m; k++) if (k != me && R[k]) v0 *= cmass(F, R[k]).A;
      for (int v = 0; v < Kv; v++) c0[v] = v0;
    } else cnode(F, x.kid[0], R, D, c0);
    cnode(F, x.kid[1], R, D, c1);
    vf acc[256]; for (int k = 0; k < Kc; k++) acc[k] = splat(0);
    for (int v = 0; v < Kv; v++) { const int k = sm[v]; vf d = c1[v] - c0[v]; out[v] = c0[v] + s1[k] * d; acc[k] += splat(F.wv[v]) * d; }
    cupdate(E, reg, F.st->avg + size_t(x.slot) * 2 * Kc * 8, Kc, s1, acc);
  }
  F.top = top0; F.nMemo = memo0;
}

static void qtrain(const QTrain &E, int m, const int8_t *pl, const QLanes &L, const QStore &store,
                   const float *const *reachF, float *outF) {
  vf *top = reinterpret_cast<vf *>(E.pool), *out = reinterpret_cast<vf *>(outF);
  auto take = [&](int rows) { vf *p = top; top += rows; for (int k = 0; k < rows; k++) p[k] = splat(0); return p; };
  const int Kv = E.Kv, Kt = E.Kt;
  const QClasses &O = E.c[E.p];
  const vf co = splat(E.corr);
  const float *wv = O.weight, *wk = O.weight + 256;
  if (E.levels == 1) {
    const vf *R[QMAXP];
    CFrame F; cinit(F, E, E.betFrac[0], m, pl, L, store, top); F.wv = wv;
    for (int s = 0; s < m; s++) {
      R[s] = nullptr; if (s == F.me) continue;
      const QClasses &c = E.c[pl[s]]; const vf *w = rowsOf(reachF[s]); vf *r = take(Kv);
      for (int i = 0; i < c.n; i++) r[c.cls[i] & 255] += co * w[c.hand[i]];
      R[s] = r;
    }
    vf *V = take(Kv); F.top = top;
    cnode(F, 0, R, splat(1), V);
    for (int i = 0; i < O.n; i++) out[O.hand[i]] += V[O.cls[i] & 255];
    return;
  }
  // Turn: Strategien und Wegwahrscheinlichkeiten je Turn-Klasse
  CFrame F; cinit(F, E, E.betFrac[0], m, pl, L, store, top); F.wv = nullptr;
  const QTemplate &T = *F.T; const int N = T.nNodes, me = F.me;
  constexpr int MAXN = 64;
  const vf *P[MAXN][QMAXP]; vf D[MAXN], val[MAXN]; bool alive[MAXN]; const vf *S1[MAXN], *P0own[MAXN];
  const vf *Rt[QMAXP];
  for (int s = 0; s < m; s++) {
    Rt[s] = nullptr; if (s == me) continue;
    const QClasses &c = E.c[pl[s]]; const vf *w = rowsOf(reachF[s]); vf *r = take(Kt);
    for (int i = 0; i < c.n; i++) r[c.cls[i] >> 8] += co * w[c.hand[i]];
    Rt[s] = r;
  }
  auto mass = [&](int s, const vf *path) { vf t = splat(0); if (path) for (int k = 0; k < Kt; k++) t += Rt[s][k] * path[k]; else t = csum(Rt[s], Kt); return t; };
  for (int s = 0; s < m; s++) P[0][s] = nullptr;
  D[0] = splat(1); for (int i = 0; i < N; i++) alive[i] = i == 0;
  int conts[MAXN], nc = 0;
  for (int i = 0; i < N; i++) {
    if (!alive[i]) continue;
    const QTNode &x = T.nodes[i];
    if (x.kind == 2) { val[i] = D[i] * (crake(E, ld(L.pot)) - ld(L.put[E.p])); continue; }
    if (x.kind == 1) { conts[nc++] = i; continue; }
    const int s = x.seat, a = x.kid[0], b = x.kid[1]; const bool facing = x.bettor >= 0;
    vf *s1 = top, *p0 = s1 + Kt, *p1 = p0 + Kt; top += 3 * Kt;
    cstrat(store.reg + size_t(x.slot) * 2 * Kt * 8, Kt, facing, F.can[s], s1);
    const vf *base = P[i][s];
    if (base) for (int k = 0; k < Kt; k++) { p1[k] = base[k] * s1[k]; p0[k] = base[k] - p1[k]; }
    else for (int k = 0; k < Kt; k++) { p1[k] = s1[k]; p0[k] = splat(1) - s1[k]; }
    for (int q = 0; q < m; q++) P[a][q] = P[b][q] = P[i][q];
    P[b][s] = p1; P[a][s] = p0; D[a] = D[b] = D[i]; alive[b] = true; alive[a] = true;
    S1[i] = s1; P0own[i] = p0;
    if (!facing) continue;
    if (s != me) D[a] = D[i] * mass(s, p0);
    else { // eigener Fold
      vf v = -ld(L.put[E.p]) * D[i];
      for (int q = 0; q < m; q++) if (q != me && (x.in >> q & 1)) v *= mass(q, P[i][q]);
      val[i] = v; alive[a] = false;
    }
  }
  // Hände in River-Klassen umrechnen, je Ausgang des Turns
  const vf *Rr[MAXN][QMAXP]; vf *V[MAXN], *U[MAXN];
  for (int s = 0; s < m; s++) {
    if (s == me) continue;
    const vf *path[MAXN]; vf *dst[MAXN]; int k = 0;
    for (int c = 0; c < nc; c++) { Rr[c][s] = nullptr; if (!(T.nodes[conts[c]].in >> s & 1)) continue; path[k] = P[conts[c]][s]; dst[k] = take(Kv); Rr[c][s] = dst[k]; k++; }
    const QClasses &c = E.c[pl[s]]; const vf *w = rowsOf(reachF[s]);
    for (int i = 0; i < c.n; i++) {
      const vf r = co * w[c.hand[i]]; const int cl = c.cls[i], t = cl >> 8, v = cl & 255;
      for (int j = 0; j < k; j++) dst[j][v] += r * path[j][t];
    }
  }
  for (int c = 0; c < nc; c++) { V[c] = take(Kv); U[c] = take(Kt); }
  for (int c = 0; c < nc; c++) {
    const QTNode &x = T.nodes[conts[c]];
    QLanes Nx; int8_t npl[QMAXP], seat[QMAXP];
    const int nm = csettle(F, x, Nx, npl, seat);
    CFrame G; cinit(G, E, E.betFrac[1], nm, npl, Nx, store.next[x.cont], top); G.wv = wv;
    const vf *R[QMAXP]; for (int a = 0; a < nm; a++) R[a] = seat[a] == me ? nullptr : Rr[c][seat[a]];
    cnode(G, 0, R, D[conts[c]], V[c]);
  }
  // Fold-Ausgänge des Turns je Klasse
  vf *Fo = take(Kt);
  for (int i = 0; i < N; i++) {
    if (!alive[i]) continue;
    const QTNode &x = T.nodes[i];
    const vf *path = x.kind == 2 ? P[i][me] : x.kind == 0 && x.seat == me && x.bettor >= 0 ? P0own[i] : nullptr;
    if (path) for (int k = 0; k < Kt; k++) Fo[k] += path[k] * val[i];
  }
  // Eigene Hände: Wert je Hand und Summe je Turn-Klasse
  const vf *mine[MAXN]; for (int c = 0; c < nc; c++) mine[c] = P[conts[c]][me];
  for (int i = 0; i < O.n; i++) {
    const int h = O.hand[i], cl = O.cls[i], t = cl >> 8, v = cl & 255; const vf w = splat(E.wt[h]);
    vf o = Fo[t];
    for (int c = 0; c < nc; c++) { const vf y = V[c][v]; U[c][t] += w * y; o += mine[c][t] * y; }
    out[h] += o;
  }
  // Rückwärts: Regrets der Turn-Klassen
  vf *X[MAXN]; int nx = 0; for (int c = 0; c < nc; c++) X[conts[c]] = U[c];
  (void)nx;
  for (int i = N - 1; i >= 0; i--) {
    if (!alive[i]) continue;
    const QTNode &x = T.nodes[i];
    if (x.kind == 1) continue;
    X[i] = top; top += Kt;
    if (x.kind == 2) { for (int k = 0; k < Kt; k++) X[i][k] = splat(wk[k]) * val[i]; continue; }
    const vf *b = X[x.kid[1]];
    if (x.seat != me) { const vf *a = X[x.kid[0]]; for (int k = 0; k < Kt; k++) X[i][k] = a[k] + b[k]; continue; }
    vf acc[256];
    if (x.bettor >= 0) for (int k = 0; k < Kt; k++) { const vf a = splat(wk[k]) * val[i]; acc[k] = b[k] - a; X[i][k] = a + S1[i][k] * acc[k]; }
    else { const vf *a = X[x.kid[0]]; for (int k = 0; k < Kt; k++) { acc[k] = b[k] - a[k]; X[i][k] = a[k] + S1[i][k] * acc[k]; } }
    cupdate(E, store.reg + size_t(x.slot) * 2 * Kt * 8, store.avg + size_t(x.slot) * 2 * Kt * 8, Kt, S1[i], acc);
  }
}

static void toRows8(const float *const *cols, int lanes, int H, float *rows) { toRows(cols, lanes, H, reinterpret_cast<vf *>(rows)); }
static void toCols8(const float *rows, int lanes, int H, float *const *cols) { toCols(rowsOf(rows), lanes, H, cols); }

static bool anyPos(const float *x, int H) {
  vi m = {};
  for (int h = 0; h < H; h += 8) m |= ld(x + h) > 0;
  for (int i = 0; i < 8; i++) if (m[i]) return true;
  return false;
}
static float sum(const float *x, int H) {
  vf a = splat(0);
  for (int h = 0; h < H; h += 8) a += ld(x + h);
  return hsum(a);
}
static float dot(const float *x, const float *y, int H) {
  vf a = splat(0);
  for (int h = 0; h < H; h += 8) a += ld(x + h) * ld(y + h);
  return hsum(a);
}

extern const Kernels table;
const Kernels table = {KNAME,   match16,  match32,  norm16,   norm32,   update16, update32,
                       mix,     maxOf,    mul,      add,      axpy,     lin2,     showdown,
                       blockers, matvec8, matvec8t, matvec16, matvec16t, strips, pairs8,
                       pairs16,  qstreet,  qtrain, toRows8, toCols8, anyPos,   sum,      dot};

} // namespace KNS
} // namespace ps
