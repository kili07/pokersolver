// Grundlagen: Speicher, Zufall, kleine Helfer. Kein Code, der an ein
// Betriebssystem oder einen Prozessor gebunden ist (siehe platform.hpp).
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <type_traits>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace ps {

void *bigAlloc(size_t bytes);           // genullt, 64-Byte-ausgerichtet
void bigFree(void *p, size_t bytes);

// Zusammenhängender, ausgerichteter und genullter Speicher.
template <class T> class Buffer {
public:
  Buffer() = default;
  explicit Buffer(size_t n) { resize(n); }
  Buffer(const Buffer &) = delete;
  Buffer &operator=(const Buffer &) = delete;
  Buffer(Buffer &&o) noexcept { swap(o); }
  Buffer &operator=(Buffer &&o) noexcept {
    if (this != &o) { release(); swap(o); }
    return *this;
  }
  ~Buffer() { release(); }

  void resize(size_t n) {
    release();
    if (!n) return;
    p_ = static_cast<T *>(bigAlloc(n * sizeof(T)));
    n_ = n;
  }
  void zero() { if (p_) std::memset(static_cast<void *>(p_), 0, n_ * sizeof(T)); }
  void release() {
    if (p_) bigFree(p_, n_ * sizeof(T));
    p_ = nullptr; n_ = 0;
  }
  T *data() { return p_; }
  const T *data() const { return p_; }
  size_t size() const { return n_; }
  bool empty() const { return n_ == 0; }
  T &operator[](size_t i) { return p_[i]; }
  const T &operator[](size_t i) const { return p_[i]; }

private:
  void swap(Buffer &o) { std::swap(p_, o.p_); std::swap(n_, o.n_); }
  T *p_ = nullptr;
  size_t n_ = 0;
};

// Stapelspeicher für Zwischenvektoren. Jeder Thread hat einen eigenen.
// Reicht der Platz nicht, kommt ein weiterer Block dazu.
class Arena {
public:
  explicit Arena(size_t floats = 1 << 18) { blocks_.emplace_back(floats); }
  float *alloc(size_t n) {
    n = (n + 15) & ~size_t(15);
    while (top_ + n > blocks_[cur_].size()) {
      if (cur_ + 1 == blocks_.size()) blocks_.emplace_back(std::max(n, blocks_[cur_].size() * 2));
      cur_++; top_ = 0;
    }
    float *p = blocks_[cur_].data() + top_;
    top_ += n;
    return p;
  }
  struct Mark { size_t cur, top; };
  Mark mark() const { return {cur_, top_}; }
  void release(Mark m) { cur_ = m.cur; top_ = m.top; }

private:
  std::vector<Buffer<float>> blocks_;
  size_t cur_ = 0, top_ = 0;
};

struct ArenaScope {
  Arena &a; Arena::Mark m;
  explicit ArenaScope(Arena &x) : a(x), m(x.mark()) {}
  ~ArenaScope() { a.release(m); }
  ArenaScope(const ArenaScope &) = delete;
};

// xoshiro256**
struct Rng {
  uint64_t s[4];
  explicit Rng(uint64_t seed = 1) {
    for (auto &x : s) {
      seed += 0x9e3779b97f4a7c15ull;
      uint64_t z = seed;
      z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
      z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
      x = z ^ (z >> 31);
    }
  }
  static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
  uint64_t next() {
    uint64_t r = rotl(s[1] * 5, 7) * 9, t = s[1] << 17;
    s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3];
    s[2] ^= t; s[3] = rotl(s[3], 45);
    return r;
  }
  uint32_t below(uint32_t n) { return uint32_t((uint64_t(uint32_t(next() >> 32)) * n) >> 32); }
  double unit() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
};

inline size_t roundUp(size_t n, size_t k) { return (n + k - 1) / k * k; }
template <class T> inline int popcount(T x) { return __builtin_popcountll(static_cast<unsigned long long>(static_cast<std::make_unsigned_t<T>>(x))); }

} // namespace ps
