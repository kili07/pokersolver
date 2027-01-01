#include "ranges.hpp"
#include <cctype>

namespace ps {

// Reihenfolge nach Spielwert (Equity gegen starke und gegen zufällige Hände
// gemischt, berechnet mit diesem Programm, siehe tools/hand_order).
static const char *ORDER_TEXT =
#include "hand_order.inc"
    ;

static int parseClassToken(const std::string &t, size_t &i, int &hi, int &lo, char &kind) {
  // liest zwei Ränge und optional s/o; 0 = ok
  if (i + 1 >= t.size()) return 1;
  int a = parseRank(t[i]), b = parseRank(t[i + 1]);
  if (a < 0 || b < 0) return 1;
  i += 2;
  hi = std::max(a, b); lo = std::min(a, b);
  kind = 0;
  if (i < t.size()) {
    char c = char(std::tolower(static_cast<unsigned char>(t[i])));
    if (c == 's' || c == 'o') { kind = c; i++; }
  }
  if (hi == lo && kind) return 1;
  return 0;
}

static void setClass(Range &r, int hi, int lo, char kind, float w) {
  int a = 12 - hi, b = 12 - lo;
  auto put = [&](int cls) { for (int i = 0; i < NCOMBO; i++) if (COMBO.cls[i] == cls) r.w[i] = w; };
  if (hi == lo) { put(classIndex(a, a)); return; }
  if (kind != 'o') put(classIndex(a, b));
  if (kind != 's') put(classIndex(b, a));
}

const std::array<uint8_t, NCLASS> &strengthOrder() {
  static const std::array<uint8_t, NCLASS> o = [] {
    std::array<uint8_t, NCLASS> out{};
    std::vector<bool> seen(NCLASS, false);
    int n = 0;
    std::string t = ORDER_TEXT, tok;
    auto flush = [&] {
      if (tok.empty()) return;
      size_t i = 0; int hi, lo; char k;
      if (!parseClassToken(tok, i, hi, lo, k)) {
        int a = 12 - hi, b = 12 - lo;
        int c = hi == lo ? classIndex(a, a) : k == 'o' ? classIndex(b, a) : classIndex(a, b);
        if (!seen[c] && n < NCLASS) { seen[c] = true; out[n++] = uint8_t(c); }
      }
      tok.clear();
    };
    for (char c : t) { if (c == ' ' || c == '\n') flush(); else tok += c; }
    flush();
    for (int c = 0; c < NCLASS; c++) if (!seen[c]) out[n++] = uint8_t(c);
    return out;
  }();
  return o;
}

Range topPercent(double pct) {
  double left = std::clamp(pct, 0.0, 100.0) / 100.0 * NCOMBO;
  std::array<float, NCLASS> c{};
  for (uint8_t k : strengthOrder()) {
    if (left <= 0) break;
    double n = COMBO.clsCount[k];
    c[k] = float(std::min(1.0, left / n));
    left -= n;
  }
  return Range::fromClasses(c.data());
}

Range parseRange(const std::string &s) {
  Range r;
  std::string t;
  std::vector<std::string> toks;
  auto isSep = [](char c) { return c == ',' || c == ';' || c == '\n' || c == '\r' || c == '\t' || c == ' '; };
  // Leerzeichen um "-" und ":" schlucken
  std::string clean;
  for (size_t i = 0; i < s.size(); i++) {
    char c = s[i];
    if (c == ' ') {
      size_t j = i; while (j < s.size() && s[j] == ' ') j++;
      char nx = j < s.size() ? s[j] : 0, pv = clean.empty() ? 0 : clean.back();
      if (nx == '-' || nx == ':' || pv == '-' || pv == ':') { i = j - 1; continue; }
    }
    clean += c;
  }
  for (char c : clean) {
    if (isSep(c)) { if (!t.empty()) toks.push_back(t); t.clear(); }
    else t += c;
  }
  if (!t.empty()) toks.push_back(t);

  for (std::string &full : toks) {
    std::string k = full;
    float w = 1;
    if (auto p = k.find(':'); p != std::string::npos) {
      std::string ws = k.substr(p + 1);
      bool pct = !ws.empty() && ws.back() == '%';
      char *end = nullptr;
      w = std::strtof(ws.c_str(), &end);
      if (end == ws.c_str()) throw std::runtime_error("Gewicht unverständlich: " + full);
      if (pct) w /= 100;
      w = std::clamp(w, 0.0f, 1.0f);
      k = k.substr(0, p);
    }
    std::string low;
    for (char c : k) low += char(std::tolower(static_cast<unsigned char>(c)));
    if (low == "random" || low == "alle" || low == "any" || low == "any2") {
      for (auto &x : r.w) x = w;
      continue;
    }
    if (!k.empty() && k.back() == '%') {
      Range q = topPercent(std::strtod(k.c_str(), nullptr));
      for (int i = 0; i < NCOMBO; i++) if (q.w[i] > 0) r.w[i] = q.w[i] * w;
      continue;
    }
    // Einzelne Kombination: AhKd
    if (k.size() == 4 && parseRank(k[0]) >= 0 && parseSuit(k[1]) >= 0 && parseRank(k[2]) >= 0 && parseSuit(k[3]) >= 0) {
      int a = mkCard(parseRank(k[0]), parseSuit(k[1])), b = mkCard(parseRank(k[2]), parseSuit(k[3]));
      if (a == b) throw std::runtime_error("Karte doppelt: " + full);
      r.w[comboIndex(a, b)] = w;
      continue;
    }
    size_t i = 0; int hi, lo; char kind;
    if (parseClassToken(k, i, hi, lo, kind)) throw std::runtime_error("Range unverständlich: " + full);
    if (i == k.size()) { setClass(r, hi, lo, kind, w); continue; }
    if (k[i] == '+' && i + 1 == k.size()) {
      if (hi == lo) for (int x = hi; x <= 12; x++) setClass(r, x, x, 0, w);
      else for (int x = lo; x < hi; x++) setClass(r, hi, x, kind, w);
      continue;
    }
    if (k[i] == '-') {
      i++;
      int h2, l2; char k2;
      if (parseClassToken(k, i, h2, l2, k2) || i != k.size()) throw std::runtime_error("Range unverständlich: " + full);
      if (!kind) kind = k2;
      if (!k2) k2 = kind;
      if (kind != k2) throw std::runtime_error("Range unverständlich: " + full);
      if (hi == lo && h2 == l2) {
        for (int x = std::min(hi, h2); x <= std::max(hi, h2); x++) setClass(r, x, x, 0, w);
      } else if (hi == h2 && hi != lo && h2 != l2) {
        for (int x = std::min(lo, l2); x <= std::max(lo, l2); x++) setClass(r, hi, x, kind, w);
      } else if (hi - lo == h2 - l2 && hi != lo) {
        int d = hi - lo;
        for (int x = std::min(hi, h2); x <= std::max(hi, h2); x++) setClass(r, x, x - d, kind, w);
      } else throw std::runtime_error("Range unverständlich: " + full);
      continue;
    }
    throw std::runtime_error("Range unverständlich: " + full);
  }
  return r;
}

static std::string weightStr(float w) {
  if (w >= 0.9995f) return "";
  char b[16]; std::snprintf(b, sizeof b, ":%.3f", double(w));
  std::string s = b;
  while (s.back() == '0') s.pop_back();
  if (s.back() == '.') s.pop_back();
  return s;
}

std::string formatRange(const Range &r) {
  // Gleich gewichtete Klassen zusammenfassen, Rest als Einzelkombinationen
  float lo[NCLASS], hi[NCLASS];
  std::fill(lo, lo + NCLASS, 2.f); std::fill(hi, hi + NCLASS, -1.f);
  auto q = [](float x) { return std::round(x * 1000) / 1000; };
  for (int i = 0; i < NCOMBO; i++) {
    float w = q(r.w[i]); int c = COMBO.cls[i];
    lo[c] = std::min(lo[c], w); hi[c] = std::max(hi[c], w);
  }
  std::vector<std::string> out;
  auto uni = [&](int c) { return lo[c] == hi[c] ? hi[c] : -1.f; };
  // Paare
  for (int x = 0; x < 13;) {
    float w = uni(classIndex(x, x));
    if (w <= 0) { x++; continue; }
    int y = x;
    while (y + 1 < 13 && uni(classIndex(y + 1, y + 1)) == w) y++;
    std::string a = className(classIndex(x, x)), b = className(classIndex(y, y));
    out.push_back((x == y ? a : x == 0 ? b + "+" : a + "-" + b) + weightStr(w));
    x = y + 1;
  }
  for (int suited = 1; suited >= 0; suited--)
    for (int h = 0; h < 12; h++)
      for (int l = h + 1; l < 13;) {
        auto cl = [&](int z) { return suited ? classIndex(h, z) : classIndex(z, h); };
        float w = uni(cl(l));
        if (w <= 0) { l++; continue; }
        int m = l;
        while (m + 1 < 13 && uni(cl(m + 1)) == w) m++;
        std::string a = className(cl(l)), b = className(cl(m));
        out.push_back((l == m ? a : l == h + 1 ? b + "+" : a + "-" + b) + weightStr(w));
        l = m + 1;
      }
  for (int i = 0; i < NCOMBO; i++) {
    int c = COMBO.cls[i];
    if (lo[c] != hi[c] && q(r.w[i]) > 0) out.push_back(comboStr(i) + weightStr(q(r.w[i])));
  }
  std::string s;
  for (auto &t : out) { if (!s.empty()) s += ","; s += t; }
  return s;
}

} // namespace ps
