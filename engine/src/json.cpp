#include "json.hpp"

namespace ps {

static const Json NONE;
const Json &Json::operator[](const std::string &k) const {
  if (type == Obj) for (auto &x : o) if (x.first == k) return x.second;
  return NONE;
}
const Json &Json::operator[](size_t i) const { return type == Arr && i < a.size() ? a[i] : NONE; }

namespace {
struct Reader {
  const std::string &t;
  size_t i = 0;
  [[noreturn]] void fail(const char *m) const { throw std::runtime_error(std::string("JSON: ") + m + " an Stelle " + std::to_string(i)); }
  void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r')) i++; }
  bool lit(const char *w) { size_t n = std::strlen(w); if (t.compare(i, n, w)) return false; i += n; return true; }
  static void utf8(std::string &s, uint32_t c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
  }
  uint32_t hex4() {
    if (i + 4 > t.size()) fail("Zeichencode unvollständig");
    uint32_t v = 0;
    for (int k = 0; k < 4; k++) {
      char c = t[i++]; v <<= 4;
      if (c >= '0' && c <= '9') v |= uint32_t(c - '0'); else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10); else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10); else fail("Zeichencode ungültig");
    }
    return v;
  }
  std::string str() {
    std::string s; i++;
    for (;;) {
      if (i >= t.size()) fail("Text nicht geschlossen");
      char c = t[i++];
      if (c == '"') return s;
      if (c != '\\') { s += c; continue; }
      if (i >= t.size()) fail("Text nicht geschlossen");
      c = t[i++];
      switch (c) {
      case 'n': s += '\n'; break; case 't': s += '\t'; break; case 'r': s += '\r'; break; case 'b': s += '\b'; break; case 'f': s += '\f'; break;
      case 'u': {
        uint32_t u = hex4();
        if (u >= 0xD800 && u < 0xDC00 && i + 6 <= t.size() && t[i] == '\\' && t[i + 1] == 'u') { i += 2; uint32_t l = hex4(); u = 0x10000 + ((u - 0xD800) << 10) + ((l - 0xDC00) & 0x3FF); }
        utf8(s, u); break;
      }
      default: s += c;
      }
    }
  }
  Json value(int depth) {
    if (depth > 64) fail("zu tief verschachtelt");
    ws();
    if (i >= t.size()) fail("Ende erreicht");
    Json v; const char c = t[i];
    if (c == '{') {
      v.type = Json::Obj; i++; ws();
      if (i < t.size() && t[i] == '}') { i++; return v; }
      for (;;) {
        ws(); if (i >= t.size() || t[i] != '"') fail("Schlüssel erwartet");
        std::string k = str(); ws();
        if (i >= t.size() || t[i++] != ':') fail("Doppelpunkt erwartet");
        v.o.emplace_back(std::move(k), value(depth + 1)); ws();
        if (i >= t.size()) fail("Objekt nicht geschlossen");
        if (t[i] == ',') { i++; continue; }
        if (t[i] == '}') { i++; return v; }
        fail("Komma erwartet");
      }
    }
    if (c == '[') {
      v.type = Json::Arr; i++; ws();
      if (i < t.size() && t[i] == ']') { i++; return v; }
      for (;;) {
        v.a.push_back(value(depth + 1)); ws();
        if (i >= t.size()) fail("Liste nicht geschlossen");
        if (t[i] == ',') { i++; continue; }
        if (t[i] == ']') { i++; return v; }
        fail("Komma erwartet");
      }
    }
    if (c == '"') { v.type = Json::Str; v.s = str(); return v; }
    if (lit("true")) { v.type = Json::Bool; v.b = true; return v; }
    if (lit("false")) { v.type = Json::Bool; return v; }
    if (lit("null")) return v;
    if (c != '-' && (c < '0' || c > '9')) fail("unerwartetes Zeichen");
    const char *b = t.c_str() + i; char *e = nullptr;
    v.type = Json::Num; v.n = std::strtod(b, &e);
    if (e == b || !std::isfinite(v.n)) fail("Zahl ungültig");
    i += size_t(e - b);
    return v;
  }
};
} // namespace

Json Json::parse(const std::string &s) {
  Reader r{s};
  Json v = r.value(0);
  r.ws();
  if (r.i != s.size()) r.fail("Rest hinter dem Ende");
  return v;
}

JsonOut &JsonOut::val(double v, int digits) {
  if (!std::isfinite(v)) return null();
  sep();
  char b[40]; std::snprintf(b, sizeof b, "%.*g", digits, v);
  s += b; return *this;
}
JsonOut &JsonOut::val(const std::string &v) {
  sep(); s += '"';
  for (unsigned char c : v) switch (c) {
    case '"': s += "\\\""; break; case '\\': s += "\\\\"; break; case '\n': s += "\\n"; break; case '\r': s += "\\r"; break; case '\t': s += "\\t"; break;
    default: if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); s += b; } else s += char(c);
  }
  s += '"'; return *this;
}

} // namespace ps
