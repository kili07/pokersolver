#include "zip.hpp"

namespace ps {

namespace {
struct Bits {
  const uint8_t *p; size_t n, at = 0; uint32_t buf = 0; int cnt = 0; bool bad = false;
  int get(int k) {
    while (cnt < k) { if (at >= n) { bad = true; return 0; } buf |= uint32_t(p[at++]) << cnt; cnt += 8; }
    int v = int(buf & ((1u << k) - 1)); buf >>= k; cnt -= k; return v;
  }
};
struct Huff {
  uint16_t count[16] = {}, sym[320] = {};
  bool build(const uint8_t *len, int n) {
    std::fill(count, count + 16, uint16_t(0));
    for (int i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    int left = 1; for (int i = 1; i < 16; i++) { left = left * 2 - count[i]; if (left < 0) return false; }
    uint16_t at[16] = {}; for (int i = 1; i < 15; i++) at[i + 1] = uint16_t(at[i] + count[i]);
    for (int i = 0; i < n; i++) if (len[i]) sym[at[len[i]]++] = uint16_t(i);
    return true;
  }
  int read(Bits &b) const {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
      code |= b.get(1); if (b.bad) return -1;
      int c = count[l];
      if (code - c < first) return sym[index + (code - first)];
      index += c; first = (first + c) << 1; code <<= 1;
    }
    return -1;
  }
};
uint32_t u32(const std::string &d, size_t i) { return uint32_t(uint8_t(d[i])) | uint32_t(uint8_t(d[i + 1])) << 8 | uint32_t(uint8_t(d[i + 2])) << 16 | uint32_t(uint8_t(d[i + 3])) << 24; }
uint32_t u16(const std::string &d, size_t i) { return uint32_t(uint8_t(d[i])) | uint32_t(uint8_t(d[i + 1])) << 8; }
} // namespace

bool inflateRaw(const uint8_t *in, size_t n, std::string &out, size_t maxOut) {
  static const uint16_t LB[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t LE[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t DB[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const uint8_t DE[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  Bits b{in, n};
  for (int last = 0; !last;) {
    last = b.get(1); const int type = b.get(2);
    if (b.bad) return false;
    if (type == 0) {
      b.buf = 0; b.cnt = 0;
      if (b.at + 4 > n) return false;
      size_t len = in[b.at] | size_t(in[b.at + 1]) << 8, inv = in[b.at + 2] | size_t(in[b.at + 3]) << 8;
      b.at += 4;
      if ((len ^ 0xFFFF) != inv || b.at + len > n || out.size() + len > maxOut) return false;
      out.append(reinterpret_cast<const char *>(in) + b.at, len); b.at += len;
      continue;
    }
    if (type == 3) return false;
    Huff L, D; uint8_t len[320] = {};
    if (type == 1) {
      for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
      L.build(len, 288); std::fill(len, len + 30, uint8_t(5)); D.build(len, 30);
    } else {
      static const uint8_t ORD[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
      const int nl = b.get(5) + 257, nd = b.get(5) + 1, nc = b.get(4) + 4;
      if (b.bad || nl > 286 || nd > 30) return false;
      for (int i = 0; i < nc; i++) len[ORD[i]] = uint8_t(b.get(3));
      Huff C; if (!C.build(len, 19)) return false;
      std::fill(len, len + 320, uint8_t(0));
      for (int i = 0; i < nl + nd;) {
        int s = C.read(b); if (s < 0) return false;
        if (s < 16) { len[i++] = uint8_t(s); continue; }
        int prev = 0, rep;
        if (s == 16) { if (!i) return false; prev = len[i - 1]; rep = 3 + b.get(2); } else rep = s == 17 ? 3 + b.get(3) : 11 + b.get(7);
        if (i + rep > nl + nd) return false;
        while (rep--) len[i++] = uint8_t(prev);
      }
      if (!len[256] || !L.build(len, nl) || !D.build(len + nl, nd)) return false;
    }
    for (;;) {
      int s = L.read(b);
      if (s < 0) return false;
      if (s < 256) { if (out.size() >= maxOut) return false; out += char(s); continue; }
      if (s == 256) break;
      s -= 257; if (s >= 29) return false;
      size_t len2 = LB[s] + size_t(b.get(LE[s]));
      int d = D.read(b); if (d < 0 || d >= 30) return false;
      size_t dist = DB[d] + size_t(b.get(DE[d]));
      if (b.bad || dist > out.size() || out.size() + len2 > maxOut) return false;
      for (size_t k = 0, at = out.size() - dist; k < len2; k++) out += out[at + k];
    }
  }
  return true;
}

bool isZip(const std::string &d) { return d.size() > 22 && d[0] == 'P' && d[1] == 'K' && ((d[2] == 3 && d[3] == 4) || (d[2] == 5 && d[3] == 6)); }

void readZip(const std::string &d, const std::function<void(const std::string &, const std::string &)> &f, int depth) {
  if (depth > 3) return;
  size_t e = d.size() - 22; bool found = false;
  for (size_t k = 0; k <= 65535 && !found; k++, e--) { if (u32(d, e) == 0x06054b50) { found = true; break; } if (!e) break; }
  if (!found) throw std::runtime_error("Das Zip-Archiv ist beschädigt (Inhaltsverzeichnis fehlt).");
  size_t at = u32(d, e + 16); const uint32_t files = u16(d, e + 10);
  size_t total = 0;
  for (uint32_t i = 0; i < files; i++) {
    if (at + 46 > d.size() || u32(d, at) != 0x02014b50) throw std::runtime_error("Das Zip-Archiv ist beschädigt.");
    const uint32_t flags = u16(d, at + 8), method = u16(d, at + 10), nl = u16(d, at + 28), xl = u16(d, at + 30), cl = u16(d, at + 32);
    const size_t packed = u32(d, at + 20), size = u32(d, at + 24), local = u32(d, at + 42);
    if (at + 46 + nl > d.size()) throw std::runtime_error("Das Zip-Archiv ist beschädigt.");
    const std::string name = d.substr(at + 46, nl);
    at += 46 + size_t(nl) + xl + cl;
    if (name.empty() || name.back() == '/') continue;
    if (flags & 1) throw std::runtime_error("Das Zip-Archiv ist mit einem Passwort geschützt.");
    if (local + 30 > d.size()) throw std::runtime_error("Das Zip-Archiv ist beschädigt.");
    const size_t from = local + 30 + u16(d, local + 26) + u16(d, local + 28);
    if (from + packed > d.size()) throw std::runtime_error("Das Zip-Archiv ist beschädigt oder größer als 4 GB.");
    total += size;
    if (total > (size_t(1) << 30)) throw std::runtime_error("Das Zip-Archiv ist entpackt größer als 1 GB.");
    std::string out;
    if (method == 0) out = d.substr(from, packed);
    else if (method == 8) { out.reserve(size); if (!inflateRaw(reinterpret_cast<const uint8_t *>(d.data()) + from, packed, out, size)) throw std::runtime_error("Datei im Zip-Archiv ist beschädigt: " + name); }
    else throw std::runtime_error("Unbekannte Komprimierung im Zip-Archiv: " + name);
    if (isZip(out)) readZip(out, f, depth + 1); else f(name, out);
  }
}

} // namespace ps
