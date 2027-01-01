// Handbewertung für 5 bis 7 Karten über Bitmasken je Farbe.
// Ergebnis: größer ist besser, Kategorie in den Bits ab 26.
#pragma once
#include "cards.hpp"

namespace ps {

struct StraightTable {
  uint16_t t[8192];
  StraightTable();
};
extern const StraightTable STRAIGHT;

inline uint32_t hiBit(uint32_t x) { return x ? 1u << (31 - __builtin_clz(x)) : 0; } // 0 kommt bei Boards ohne Handkarten vor, z. B. KK77
inline uint32_t keepTop(uint32_t x, int n) {
  int k = __builtin_popcount(x);
  while (k > n) { x &= x - 1; k--; }
  return x;
}

// m: vier 16-Bit-Felder (je Farbe 13 Ränge)
inline uint32_t evalMask(uint64_t m) {
  uint32_t a = m & 0x1FFF, b = (m >> 16) & 0x1FFF, c = (m >> 32) & 0x1FFF, d = (m >> 48) & 0x1FFF;
  uint32_t any = a | b | c | d;
  uint32_t f = 0;
  if (__builtin_popcount(a) >= 5) f = a;
  else if (__builtin_popcount(b) >= 5) f = b;
  else if (__builtin_popcount(c) >= 5) f = c;
  else if (__builtin_popcount(d) >= 5) f = d;
  if (f) {
    uint32_t s = STRAIGHT.t[f];
    if (s) return (8u << 26) | s;
  }
  uint32_t two = (a & b) | (c & d) | ((a | b) & (c | d));
  if (!two) {
    if (f) return (5u << 26) | keepTop(f, 5);
    uint32_t s = STRAIGHT.t[any];
    if (s) return (4u << 26) | s;
    return keepTop(any, 5);
  }
  uint32_t three = ((a & b) & (c | d)) | ((c & d) & (a | b));
  if (three) {
    uint32_t four = a & b & c & d;
    if (four) return (7u << 26) | (four << 13) | hiBit(any & ~four);
    uint32_t t = hiBit(three), rest = two & ~t;
    if (rest) return (6u << 26) | (t << 13) | hiBit(rest);
    if (f) return (5u << 26) | keepTop(f, 5);
    uint32_t s = STRAIGHT.t[any];
    if (s) return (4u << 26) | s;
    return (3u << 26) | (t << 13) | keepTop(any & ~t, 2);
  }
  if (f) return (5u << 26) | keepTop(f, 5);
  uint32_t s = STRAIGHT.t[any];
  if (s) return (4u << 26) | s;
  uint32_t hi = hiBit(two), rest = two & ~hi;
  if (rest) {
    uint32_t lo = hiBit(rest);
    return (2u << 26) | ((hi | lo) << 13) | hiBit(any & ~(hi | lo));
  }
  return (1u << 26) | (hi << 13) | keepTop(any & ~hi, 3);
}

inline int categoryOf(uint32_t v) { return int(v >> 26); }
const char *categoryName(int c);

inline uint64_t maskOf(const int *cards, int n) {
  uint64_t m = 0;
  for (int i = 0; i < n; i++) m |= cardBit(cards[i]);
  return m;
}

} // namespace ps
