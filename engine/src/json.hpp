// Kleines JSON: Json zum Lesen, JsonOut zum Schreiben.
#pragma once
#include "common.hpp"

namespace ps {

class Json {
public:
  enum Type : uint8_t { Null, Bool, Num, Str, Arr, Obj };
  static Json parse(const std::string &s); // wirft bei ungültigem Text
  bool isNull() const { return type == Null; }
  bool has(const std::string &k) const { return !(*this)[k].isNull(); }
  const Json &operator[](const std::string &k) const; // fehlt der Schlüssel: Null
  const Json &operator[](size_t i) const;
  size_t size() const { return type == Arr ? a.size() : type == Obj ? o.size() : 0; }
  double num(double d = 0) const { return type == Num ? n : type == Bool ? double(b) : d; }
  int integer(int d = 0) const { return type == Num ? int(std::clamp(n, -2e9, 2e9)) : type == Bool ? int(b) : d; }
  bool boolean(bool d = false) const { return type == Bool ? b : type == Num ? n != 0 : d; }
  std::string str(const std::string &d = "") const { return type == Str ? s : d; }
  std::vector<float> floats() const { std::vector<float> v; for (auto &x : a) v.push_back(float(x.num())); return v; }

  Type type = Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Json> a;
  std::vector<std::pair<std::string, Json>> o;
};

class JsonOut {
public:
  std::string s;
  JsonOut &obj() { sep(); s += '{'; comma_ = false; return *this; }
  JsonOut &end() { s += '}'; comma_ = true; return *this; }
  JsonOut &arr() { sep(); s += '['; comma_ = false; return *this; }
  JsonOut &endArr() { s += ']'; comma_ = true; return *this; }
  JsonOut &key(const char *k) { sep(); s += '"'; s += k; s += "\":"; comma_ = false; return *this; }
  JsonOut &val(double v, int digits = 6);
  JsonOut &val(float v, int digits = 5) { return val(double(v), digits); }
  JsonOut &val(int64_t v) { sep(); s += std::to_string(v); return *this; }
  JsonOut &val(int v) { return val(int64_t(v)); }
  JsonOut &val(uint64_t v) { sep(); s += std::to_string(v); return *this; }
  JsonOut &val(bool v) { sep(); s += v ? "true" : "false"; return *this; }
  JsonOut &val(const std::string &v);
  JsonOut &val(const char *v) { return val(std::string(v)); }
  JsonOut &null() { sep(); s += "null"; return *this; }
  JsonOut &raw(const std::string &json) { sep(); s += json.empty() ? "null" : json; return *this; }
  template <class T> JsonOut &kv(const char *k, const T &v) { key(k); return val(v); }
  JsonOut &kv(const char *k, double v, int digits) { key(k); return val(v, digits); }
  template <class V> JsonOut &list(const char *k, const V &v, int digits = 5) {
    key(k); arr(); for (auto x : v) val(double(x), digits); return endArr();
  }

private:
  void sep() { if (comma_) s += ','; comma_ = true; }
  bool comma_ = false;
};

} // namespace ps
