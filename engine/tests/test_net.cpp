// JSON, Zip und HTTP-Server. Aufruf: test_net <datei.zip>
#include "../src/http.hpp"
#include "../src/json.hpp"
#include "../src/platform.hpp"
#include "../src/zip.hpp"
using namespace ps;
static int bad = 0;
static void check(bool ok, const char *w) { printf("%s %s\n", ok ? "ok    " : "FEHLER", w); bad += !ok; }
static bool throws(const std::function<void()> &f) { try { f(); } catch (const std::exception &) { return true; } return false; }
int main(int argc, char **argv) {
  Json j = Json::parse(" {\"a\": [1, -2.5e3, true, null, \"x\\n\\u00e4\\ud83d\\ude00\\\"\"], \"b\": {\"c\": {}}} ");
  check(j["a"].size() == 5 && j["a"][1].num() == -2500 && j["a"][2].boolean() && j["a"][3].isNull() && j["a"][4].str() == "x\nä\xF0\x9F\x98\x80\"" && j["b"]["c"].type == Json::Obj && j["z"]["y"].isNull(), "JSON lesen");
  for (const char *s : {"", "{", "[1,]", "{\"a\" 1}", "[1] 2", "\"abc", "nul", "{\"a\":1,}", "[1e999]"}) check(throws([&] { Json::parse(s); }), (std::string("JSON abgelehnt: ") + s).c_str());
  check(throws([] { Json::parse(std::string(500, '[')); }), "JSON zu tief");
  JsonOut o; o.obj().kv("a", 1).kv("b", 2.5).kv("c", "x\"\n\x01").key("d").arr().val(true).null().obj().end().val(NAN).endArr().list("e", std::vector<float>{1, 2}).end();
  check(o.s == "{\"a\":1,\"b\":2.5,\"c\":\"x\\\"\\n\\u0001\",\"d\":[true,null,{},null],\"e\":[1,2]}", "JSON schreiben"); Json::parse(o.s);
  if (argc > 1) {
    std::string z; readFile(argv[1], z); int n = 0; size_t bytes = 0; uint64_t h = 0;
    readZip(z, [&](const std::string &name, const std::string &t) { n++; bytes += t.size(); for (unsigned char c : t) h = h * 131 + c; if (n < 4) printf("       %s %zu\n", name.c_str(), t.size()); });
    printf("       %d Dateien, %zu Bytes, Prüfsumme %016llx\n", n, bytes, static_cast<unsigned long long>(h));
    // Beschädigte Archive dürfen nur eine Meldung auslösen, nie abstürzen
    Rng g(5); int thrown = 0; for (int k = 0; k < 400; k++) { std::string y = z.substr(0, 1 << 16); if (z.size() <= size_t(1 << 16)) { for (int q = 0; q < 6; q++) y[g.below(uint32_t(y.size()))] = char(g.below(256)); } else y = z.substr(z.size() - 40000); try { if (isZip(y) || y.size() > 22) readZip(y, [](const std::string &, const std::string &) {}); } catch (const std::exception &) { thrown++; } }
    printf("       beschädigt: %d von 400 abgelehnt\n", thrown);
  }
  HttpServer s;
  check(s.start(0, [](const HttpRequest &q, HttpResponse &r) { r.body = q.method + " " + q.path + " " + q.q("a") + " " + std::to_string(q.body.size()); }), "Server startet");
  check(httpGetLocal(s.port(), "/x%20y?a=%C3%A4&b") == "GET /x y ä 0", "HTTP-Abfrage");
  if (argc > 2) { printf("PORT %d\n", s.port()); fflush(stdout); std::this_thread::sleep_for(std::chrono::seconds(atoi(argv[2]))); }
  double t0 = nowSeconds(); s.stop(); check(nowSeconds() - t0 < 1, "Server beendet sich sofort");
  printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad); return bad != 0;
}
