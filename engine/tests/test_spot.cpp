// Solver-Sitzung: Ansichten, Farbsymmetrie, Karten, Sperren, Speichern und Laden, Kategorien.
#include "../src/kernels.hpp"
#include "../src/platform.hpp"
#include "../src/spot.hpp"
using namespace ps;
static int bad = 0;
static void check(bool ok, const std::string &w) { printf("%s %s\n", ok ? "ok    " : "FEHLER", w.c_str()); bad += !ok; }
static void waitDone(Spot &s) { while (s.running()) std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
static std::map<int, int> index(const Json &p) { std::map<int, int> m; for (size_t i = 0; i < p["c"].size(); i++) m[p["c"][i].integer()] = int(i); return m; }
int main(int argc, char **argv) {
  selectKernels();
  const std::string dir = argc > 1 ? argv[1] : "."; const int th = argc > 2 ? atoi(argv[2]) : cpuThreads();
  struct { const char *b, *h; Made m; Draw d; } ks[] = {{"Ks7h2d", "KcQd", M_TOPPAIR, D_NONE}, {"Ks7h2d", "Kc3d", M_TOPPAIR_WEAK, D_NONE}, {"Ks7h2d", "AsAd", M_OVERPAIR, D_NONE}, {"Ks7h2d", "7s7d", M_SET, D_NONE}, {"KsKh2d", "Kc3d", M_TRIPS, D_NONE}, {"KsKh2d", "3c3d", M_MIDPAIR, D_NONE}, {"Ks7h2d", "K7", M_TWOPAIR, D_NONE},
    {"Ks7s2d", "As4s", M_ACEHIGH, D_NUTFLUSH}, {"Ks7s2d", "6s5s", M_NOTHING, D_FLUSH}, {"9s8h2d", "JcTd", M_NOTHING, D_OESD}, {"9s8h2d", "QcJd", M_NOTHING, D_GUTSHOT}, {"9s8s2d", "JsTs", M_NOTHING, D_COMBO}, {"9s8h7d", "JcTd", M_STRAIGHT, D_NONE}, {"9s8s2s", "JsTs", M_FLUSH, D_NONE}, {"Ks7h7d", "7sKd", M_FULL, D_NONE}, {"Ks7h2d5c", "Ad3d", M_ACEHIGH, D_GUTSHOT}, {"AsKsQsJsTs", "2c2d", M_LOWPAIR, D_NONE}, {"Ks7s2d", "Qs5h", M_NOTHING, D_NONE}, {"Ks7s2d", "QsJs", M_NOTHING, D_FLUSH}, {"Ks7h2s", "Qs5s", M_NOTHING, D_FLUSH}, {"Ks7h2d", "Qs5s", M_NOTHING, D_BACKDOOR}, {"KsQhJd", "TcTd", M_LOWPAIR, D_OESD}, {"9s9h2d2c", "Ac3d", M_ACEHIGH, D_NONE}, {"5s4h3d", "Ac2d", M_STRAIGHT, D_NONE}};
  for (auto &k : ks) { std::string h = k.h; if (h.size() == 2) h = "Kd7c"; auto c = parseCards(h); HandKind x = classify(parseCards(k.b), c[0], c[1]); check(x.made == k.m && x.draw == k.d, std::string(k.b) + " " + h + ": " + MADE_NAMES[x.made] + ", " + DRAW_NAMES[x.draw]); }

  SpotConfig c;
  c.board = "Ks7s2h"; c.pot = 20; c.stack = 40; c.target = 0.15; c.maxIter = 400;
  c.range[0] = "22-AA,A2s+,KTs+,QTs+,JTs,T9s,98s,87s,AJo+,KQo"; c.range[1] = "77+,ATs+,KQs,AQo+,A5s,76s,65s";
  for (int s = 0; s < 3; s++) for (int p = 0; p < 2; p++) { c.size[s][p][0] = s ? "66" : "33,75"; c.size[s][p][1] = "60"; c.size[s][p][2] = ""; }
  Spot S(c);
  printf("%s\n", S.estimate().c_str());
  double t0 = nowSeconds(); S.start(th); 
  std::this_thread::sleep_for(std::chrono::milliseconds(300)); double t1 = nowSeconds(); Json live = Json::parse(S.node("")); printf("Ansicht während der Rechnung: %.2f s\n", nowSeconds() - t1);
  waitDone(S); printf("%s (%.1f s)\n", S.status().substr(0, 220).c_str(), nowSeconds() - t0);
  Json r = Json::parse(S.node(""));
  auto ev = [](const Json &j) { return j["players"][0]["ev"].num() + j["players"][1]["ev"].num(); };
  check(std::fabs(ev(r) - 20) < 0.02 && std::fabs(r["players"][0]["eq"].num() + r["players"][1]["eq"].num() - 1) < 1e-3, "Summe der EVs = Pot, Summe der Equitys = 1 (" + std::to_string(ev(r)) + ")");
  // Einsatz und Fold: EV-Summe = Pot am Knoten
  int betA = -1; for (size_t a = 0; a < r["actions"].size(); a++) if (r["actions"][a]["kind"].str() == "bet") betA = int(a);
  Json n1 = Json::parse(S.node("a0")); int ipBet = -1, ipCheck = -1; for (size_t a = 0; a < n1["actions"].size(); a++) { if (n1["actions"][a]["kind"].str() == "bet" && ipBet < 0) ipBet = int(a); if (n1["actions"][a]["kind"].str() == "check") ipCheck = int(a); }
  Json n2 = Json::parse(S.node("a0.a" + std::to_string(ipBet)));
  check(betA < 0 || true, "Donk-Einsätze: " + std::to_string(betA)); check(std::fabs(ev(n2) - n2["pot"].num()) < 0.05, "EV-Summe nach Einsatz = Pot (" + std::to_string(ev(n2)) + " / " + std::to_string(n2["pot"].num()) + ")");
  { const Json &p = n2["players"][0]; bool ok = true; double s0 = 0; for (size_t i = 0; i < p["c"].size(); i++) { double s = 0, e = 0; for (size_t a = 0; a < p["s"].size(); a++) { s += p["s"][a][i].num(); e += p["s"][a][i].num() * p["e"][a][i].num(); } ok &= std::fabs(s - 1) < 0.02 && std::fabs(e - p["v"][i].num()) < 0.08; ok &= std::fabs(p["e"][0][i].num()) < 1e-3; s0 += s; } check(ok && s0 > 0, "Strategien ergeben 1, Mittel der Aktions-EVs = EV, Fold = 0"); }
  // Karte: Karo und Kreuz sind gleichwertig, die Hände tauschen mit
  const std::string way = "a0.a" + std::to_string(ipCheck);
  Json td = Json::parse(S.node(way + ".Td")), tc = Json::parse(S.node(way + ".Tc")), ts = Json::parse(S.node(way + ".Ts"));
  { bool ok = td["players"][0]["c"].size() == tc["players"][0]["c"].size(); auto a = index(td["players"][0]), b = index(tc["players"][0]); auto sw = [](int c2) { int s = suitOf(c2); return mkCard(rankOf(c2), s == 0 ? 1 : s == 1 ? 0 : s); }; int cnt = 0;
    for (auto &x : a) { int j = comboIndex(sw(COMBO.c1[x.first]), sw(COMBO.c2[x.first])); auto it = b.find(j); if (it == b.end()) { ok = false; continue; } ok &= std::fabs(td["players"][0]["v"][size_t(x.second)].num() - tc["players"][0]["v"][size_t(it->second)].num()) < 1e-3 && td["players"][0]["m"][size_t(x.second)].integer() == tc["players"][0]["m"][size_t(it->second)].integer() && td["players"][0]["d"][size_t(x.second)].integer() == tc["players"][0]["d"][size_t(it->second)].integer(); cnt++; }
    check(ok && cnt > 100, "Td und Tc gleichwertig, Hände richtig vertauscht (" + std::to_string(cnt) + ")"); check(std::fabs(ts["players"][0]["ev"].num() - td["players"][0]["ev"].num()) > 1e-3, "Ts ist eine andere Karte"); }
  Json rv = Json::parse(S.node(way + ".Td.a0.a0.Tc")); check(rv["street"].integer() == 2 && rv["board"].size() == 5 && std::fabs(ev(rv) - 20) < 0.05, "River nach vertauschten Farben: EV-Summe " + std::to_string(ev(rv)));
  t1 = nowSeconds(); Json ro = Json::parse(S.runouts(way)); printf("Kartenübersicht: %zu Karten, %.2f s\n", ro["cards"].size(), nowSeconds() - t1);
  { double e = 0; for (auto &x : ro["cards"].a) e += x["ev"][0].num(); Json w = Json::parse(S.node(way)); check(ro["cards"].size() == 49 && std::fabs(e / 49 - w["players"][0]["ev"].num()) < 0.3, "Mittel über alle Turnkarten passt (" + std::to_string(e / 49) + " / " + std::to_string(w["players"][0]["ev"].num()) + ")"); double q = 0; for (auto &x : ro["cards"].a) if (x["card"].str() == "Td") q = x["ev"][0].num(); check(std::fabs(q - td["players"][0]["ev"].num()) < 1e-3, "Td in der Übersicht = Td in der Ansicht"); }
  // Speichern und Laden
  const std::string f = dir + "/test.pss"; t1 = nowSeconds(); S.save(f); double t2 = nowSeconds(); auto L = Spot::load(f); std::string raw; readFile(f, raw);
  printf("Datei %.1f MB (Speicher %.1f MB), Schreiben %.2f s, Lesen %.2f s\n", raw.size() / 1e6, Json::parse(S.estimate())["bytes"].num() / 1e6, t2 - t1, nowSeconds() - t2);
  for (std::string p : {std::string(""), way + ".Td", way + ".Td.a0.a0.Tc"}) { Json a = Json::parse(S.node(p)), b = Json::parse(L->node(p)); double d = 0; for (int q = 0; q < 2; q++) d = std::max(d, std::fabs(a["players"][size_t(q)]["ev"].num() - b["players"][size_t(q)]["ev"].num())); double ds = 0; const Json &pa = a["players"][size_t(a["player"].integer())], &pb = b["players"][size_t(a["player"].integer())]; auto ib = index(pb); // sehr seltene Hände fallen durch das Runden auf 8 Bit weg
    for (size_t i = 0; i < pa["c"].size(); i++) { if (pa["w"][i].num() < 0.02) continue; auto it = ib.find(pa["c"][i].integer()); ds = std::max(ds, it == ib.end() ? 1.0 : std::fabs(pa["s"][0][i].num() - pb["s"][0][size_t(it->second)].num())); } check(d < 0.02 && ds < 0.02, "geladen wie gespeichert bei \"" + p + "\": EV " + std::to_string(d) + ", Strategie " + std::to_string(ds)); }
  raw.resize(raw.size() / 2); writeFile(f, raw); try { Spot::load(f); check(false, "halbe Datei erkannt"); } catch (const std::exception &e) { check(true, std::string("halbe Datei erkannt: ") + e.what()); } removeFile(f);
  // Sperren: IP setzt nach Check immer klein. OOP muss reagieren, EV von IP sinkt oder bleibt gleich
  const double ip0 = r["players"][1]["ev"].num();
  { JsonOut q; const Json &p = n1["players"][1]; q.obj().kv("path", "a0").key("c").arr(); for (auto &x : p["c"].a) q.val(x.integer()); q.endArr().key("s").arr(); for (size_t a = 0; a < n1["actions"].size(); a++) { q.arr(); for (size_t i = 0; i < p["c"].size(); i++) q.val(int(a) == ipBet ? 1 : 0); q.endArr(); } q.endArr().end(); S.lockNode(Json::parse(q.s)); S.start(th); waitDone(S); Json k = Json::parse(S.node("a0")); check(k["locked"].boolean() && std::fabs(k["players"][1]["f"][size_t(ipBet)].num() - 1) < 1e-3, "gesperrte Strategie bleibt fest"); Json e = Json::parse(S.node("")); check(e["players"][1]["ev"].num() <= ip0 + 0.03, "IP verliert durch die Sperre: " + std::to_string(ip0) + " -> " + std::to_string(e["players"][1]["ev"].num())); check(std::fabs(ev(e) - 20) < 0.02, "EV-Summe bleibt der Pot"); printf("%s\n", S.status().c_str() + 0); }
  S.unlockNode("a0"); S.start(th); waitDone(S); { Json e = Json::parse(S.node("")); check(std::fabs(e["players"][1]["ev"].num() - ip0) < 0.05, "ohne Sperre wieder wie vorher: " + std::to_string(e["players"][1]["ev"].num())); }
  for (const char *p : {"a9", "Kd", "a0.a0.Ks", "zz"}) { try { S.node(p); check(false, std::string("falscher Weg ") + p); } catch (const std::exception &e) { check(true, std::string(p) + ": " + e.what()); } }
  printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad); return bad != 0;
}
