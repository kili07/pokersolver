// Import, Filter, Auswertungen und Analyse. Aufruf: test_store <arbeitsordner> <threads> <dateien...>
#include "../src/analyze.hpp"
#include "../src/kernels.hpp"
#include "../src/platform.hpp"
#include "../src/views.hpp"
#include "../src/zip.hpp"
using namespace ps;
static int bad = 0;
static void check(bool ok, const std::string &w) { printf("%s %s\n", ok ? "ok    " : "FEHLER", w.c_str()); bad += !ok; }
static HttpRequest rq(std::initializer_list<std::pair<const std::string, std::string>> l) { HttpRequest r; r.query = std::map<std::string, std::string>(l); return r; }
int main(int argc, char **argv) {
  selectKernels();
  if (argc < 4) { printf("test_store <arbeitsordner> <threads> <dateien...>\n"); return 2; }
  const std::string dir = argv[1]; const int th = atoi(argv[2]);
  for (const char *e : {"", "-wal", "-shm"}) removeFile(dir + "/test.db" + e);
  Store S(dir + "/test.db");
  double t0 = nowSeconds(); int added = 0, known = 0;
  for (int k = 0; k < 2; k++) for (int i = 3; i < argc; i++) { std::string t; readFile(argv[i], t); auto one = [&](const std::string &, const std::string &x) { auto r = S.import(x); added += r.added; known += r.known; for (auto &z : r.reasons) printf("  %s: %d\n", z.first.c_str(), z.second); }; if (isZip(t)) readZip(t, one); else one("", t); }
  printf("%d neu, %d bekannt, %.2f s\n", added, known, nowSeconds() - t0);
  check(added > 0 && added == known, "zweiter Import erkennt alle Hände wieder");
  Json all = Json::parse(S.hands(rq({{"limit", "5"}}))); check(all["total"].integer() == added && all["rows"].size() == 5, "Liste");
  int sum = 0; Json f = Json::parse(S.filters()); for (auto &p : f["pos"].a) sum += Json::parse(S.hands(rq({{"pos", p[0].str()}})))["total"].integer(); check(sum == added, "Positionen ergeben zusammen alle Hände");
  Json st = Json::parse(S.stats(rq({}))); check(st["all"]["n"].integer() == added && std::fabs(st["all"]["net"].num() - all["net"].num()) < 1e-6, "Statistik passt zur Liste"); printf("  %s\n", S.stats(rq({})).substr(0, 420).c_str());
  check(Json::parse(S.graph(rq({})))["points"].size() > 2, "Verlauf");
  for (const char *q : {"AKs", "TT+", "AhKd", "HD30", "'; DROP TABLE hands; --", "%"}) { Json j = Json::parse(S.hands(rq({{"q", q}}))); printf("  Suche %-26s %d\n", q, j["total"].integer()); }
  Json fl = Json::parse(S.hands(rq({{"flags", "16"}, {"minloss", "0"}}))); check(fl["total"].integer() == st["all"]["flop"].integer(), "Filter nach Merkmalen"); check(S.totalCount() == added, "Tabelle noch da");
  for (auto &g : S.openGroups()) printf("  Gruppe %s: %d\n", g.key.c_str(), g.count);
  PreflopBook book(dir + "/preflop"); makeDirs(dir + "/preflop");
  Analyzer A(S, book); t0 = nowSeconds(); A.start(th); double said = 0;
  while (A.running()) { std::this_thread::sleep_for(std::chrono::milliseconds(300)); if (nowSeconds() - said > 20) { said = nowSeconds(); printf("  %s\n", A.status().c_str()); fflush(stdout); } }
  printf("Analyse %.1f s: %s\n", nowSeconds() - t0, A.status().c_str());
  check(S.openCount() == 0, "alle Hände bewertet");
  Json ov = Json::parse(S.overview()); printf("  %s\n", S.overview().c_str());
  Json lk = Json::parse(S.leaks(rq({}))); for (auto &g : lk["groups"].a) printf("  %-34s %4.0f Fälle, %3.0f falsch, %3.0f knapp, %7.2f bb | gespielt F/C/R %.0f/%.0f/%.0f, Solver %.1f/%.1f/%.1f\n", g["group"].str().c_str(), g["n"].num(), g["err"].num(), g["close"].num(), g["loss"].num(), g["pf"].num(), g["pc"].num(), g["pr"].num(), g["sf"].num(), g["sc"].num(), g["sr"].num());
  Json wr = Json::parse(S.hands(rq({{"result", "fehler"}, {"sort", "verlust"}, {"limit", "12"}}))); check(wr["total"].integer() == ov["withErrors"].integer(), "Filter Fehler");
  for (auto &r : wr["rows"].a) { Hand h; std::string rv; bool star; S.hand(int64_t(r["id"].num()), h, rv, star); Json v = Json::parse(rv); for (auto &d : v["decisions"].a) if (d["verdict"].integer() == 2) { printf("  %s %s auf %s | %s | Pot %.1f:", r["pos"].str().c_str(), r["cards"].str().c_str(), r["board"].str().c_str(), d["spot"].str().c_str(), d["pot"].num()); for (auto &o : d["options"].a) printf(" %s%s%.1f=%.2f(%.0f%%)", o["played"].boolean() ? "*" : "", o["kind"].str().c_str(), o["to"].num(), o["ev"].num(), o["f"].num() * 100); printf("\n"); } }
  auto due = S.dueCards(100, ""); check(int(due.size()) >= ov["withErrors"].integer(), "Übungskarten angelegt: " + std::to_string(due.size()));
  if (!due.empty()) { S.answerCard(due[0].id, 2); S.answerCard(due[0].id, 0); S.noteAnswer("fehler", "x", "y", 1, 5, 2, ""); check(S.dueCards(100, "").size() == due.size() - 1, "beantwortete Karte kommt später"); Json::parse(S.practice()); }
  { // Nach einer Lage gefiltert zählt nur der Fehler in dieser Lage
    bool ok = true; int seen = 0;
    for (auto &g : lk["groups"].a) {
      const Json l = Json::parse(S.hands(rq({{"result", "fehler"}, {"sort", "verlust"}, {"limit", "500"}, {"group", g["group"].str()}}))); double sum = 0, before = 1e9;
      for (auto &r : l["rows"].a) {
        const double x = r["here"].num(-1); ok &= x > 0 && x <= before + 1e-9 && x <= r["worst"].num() + 1e-6; before = x; sum += x; seen++;
        Hand h; std::string rv; bool star; S.hand(int64_t(r["id"].num()), h, rv, star); bool hit = false; const Json v = Json::parse(rv);
        for (auto &d : v["decisions"].a) if (d["i"].integer(-1) == r["at"].integer(-2)) hit = d["group"].str() == g["group"].str() && d["verdict"].integer() == 2;
        ok &= hit;
      }
      ok &= sum <= g["loss"].num() + 1e-3;
    }
    check(ok && seen > 0, "Liste nach Lage zeigt den Fehler dieser Lage");
  }
  { // Beim Neubewerten zählen die alten Urteile, bis die neuen da sind
    Json a = Json::parse(S.stats(rq({})))["all"], la = Json::parse(S.leaks(rq({}))); S.resetReviews(true); Json b = Json::parse(S.stats(rq({})))["all"], lb = Json::parse(S.leaks(rq({})));
    check(S.openCount() > 0 && a["reviewed"].integer() == b["reviewed"].integer() && a["errors"].integer() == b["errors"].integer() && la["hands"].integer() == lb["hands"].integer(), "Durchschnitte bleiben beim Neubewerten richtig");
    Analyzer C(S, book); C.start(th); while (C.running()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    Json c = Json::parse(S.stats(rq({})))["all"]; check(S.openCount() == 0 && a["errors"].integer() == c["errors"].integer() && std::fabs(a["loss"].num() - c["loss"].num()) < 1e-3, "zweite Bewertung ergibt dieselben Urteile");
    Json g = Json::parse(S.graph(rq({})))["points"]; check(g[0].size() == g[1].size(), "Verlauf beginnt mit einem vollständigen Punkt");
    int days = 0; const Json dl = Json::parse(S.stats(rq({})))["days"]; for (auto &d : dl.a) days += d["n"].integer(); check(days == added, "Tage ergeben zusammen alle Hände");
  }
  if (argc > 3) { HttpRequest q = rq({}); try { S.removeHands(q); check(false, "Löschen ohne Auswahl"); } catch (const std::exception &) { check(true, "Löschen ohne Auswahl abgelehnt"); } }
  { // Rake: Ohne Abzug des Anbieters gewinnen alle zusammen genau so viel, wie sie verlieren
    int seen = 0, off = 0; double most = 0;
    for (int i = 3; i < argc; i++) { std::string t; readFile(argv[i], t); ParseStats ps; auto one = [&](const std::string &, const std::string &x) { parseHands(x, ps, [&](Hand &&h) {
      bool extra = false; for (auto &p : h.players) extra |= p.extra != 0;
      if (!h.ok || extra) return;
      double sum = 0; for (size_t p = 0; p < h.players.size(); p++) { h.hero = int(p); sum += h.players[p].net() / h.bb + rakePaid(h); }
      seen++; off += std::fabs(sum) * h.bb > 0.021 + 0.01 * double(h.more.size()); most = std::max(most, std::fabs(sum));
    }); }; if (isZip(t)) readZip(t, one); else one("", t); }
    check(seen > 0 && off == 0, "ohne Rake geht jede Hand auf: " + std::to_string(seen) + " Hände, größte Abweichung " + std::to_string(most) + " bb");
    for (const char *e : {"", "-wal", "-shm"}) removeFile(dir + "/rake.db" + e);
    auto hand = [](int nr, const std::string &end) { return "Poker Hand #HD" + std::to_string(nr) + ": Hold'em No Limit ($0.05/$0.1) - 2026/11/01 12:0" + std::to_string(nr) + ":00\nTable 'T' 6-max Seat #1 is the button\nSeat 1: Hero ($10 in chips)\nSeat 2: b ($10 in chips)\nHero: posts small blind $0.05\nb: posts big blind $0.1\n*** HOLE CARDS ***\nDealt to Hero [Ah Kd]\nDealt to b \nHero: raises $1.9 to $2\nb: calls $1.9\n"
      "*** FLOP *** [2c 7d 9s]\nb: checks\nHero: checks\n*** TURN *** [2c 7d 9s] [3h]\nb: checks\nHero: checks\n*** RIVER *** [2c 7d 9s 3h] [4c]\nb: checks\nHero: checks\n" + end + "*** SUMMARY ***\nTotal pot $4 | Rake $0.2 | Jackpot $0.1 | Bingo $0 | Fortune $0 | Tax $0\nBoard [2c 7d 9s 3h 4c]\n\n"; };
    const std::string show = "Hero: shows [Ah Kd] (high card)\nb: shows [Qh Jd] (high card)\n*** SHOWDOWN ***\n";
    const std::string four = hand(1, show + "Hero collected $3.7 from pot\n") + hand(2, show + "b collected $3.7 from pot\n") + hand(3, show + "Hero collected $1.85 from pot\nb collected $1.85 from pot\n") + hand(4, show + "Hero collected $3.7 from pot\nHero: Pays Cashout Risk ($3.7)\nHero: Receives Cashout ($2)\n");
    auto rake = [&](Store &R) { std::vector<double> v; double before = 0; const Json g = Json::parse(R.graph(rq({})))["points"]; for (auto &p : g.a) { if (p[0].integer() > 0) v.push_back(p[6].num() - before); before = p[6].num(); } return v; };
    const std::vector<double> want = {3, 0, 1.5, 3 * 2 / 3.7}; auto same = [&](const std::vector<double> &v) { bool ok = v.size() == want.size(); for (size_t k = 0; ok && k < v.size(); k++) ok = std::fabs(v[k] - want[k]) < 1e-4; return ok; };
    { Store R(dir + "/rake.db"); check(R.import(four).added == 4 && same(rake(R)), "Rake-Anteil bei Sieg, Niederlage, geteiltem Pot und Cashout"); }
    { Db d(dir + "/rake.db"); d.exec("ALTER TABLE hands DROP COLUMN rake"); }
    { Store R(dir + "/rake.db"); check(same(rake(R)) && R.totalCount() == 4, "Rake-Anteil in einer alten Datenbank nachgetragen"); }
    { Store R(dir + "/rake.db"); check(same(rake(R)), "Rake-Anteil bleibt gespeichert"); }
  }
  { // Eine unlösbare Hand (Ante größer als die Stacks) darf die anderen nicht aufhalten
    for (const char *e : {"", "-wal", "-shm"}) removeFile(dir + "/kaputt.db" + e);
    Store K(dir + "/kaputt.db"); int n = 0;
    for (const char *ante : {"2000", "2"}) {
      const std::string nr = std::to_string(++n), a = std::string(": posts the ante ") + ante + "\n";
      const int r = K.import("PokerStars Hand #90" + nr + ": Tournament #5, $1+$0.10 USD Hold'em No Limit - Level I (10/20) - 2020/01/02 12:00:00 ET\nTable '5 1' 2-max Seat #1 is the button\nSeat 1: Hero (200 in chips)\nSeat 2: b (200 in chips)\n"
        "Hero" + a + "b" + a + "Hero: posts small blind 10\nb: posts big blind 20\n*** HOLE CARDS ***\nDealt to Hero [Ah Kd]\nHero: folds\nb collected " + std::to_string(20 + 2 * atoi(ante)) + " from pot\n*** SUMMARY ***\nTotal pot " + std::to_string(20 + 2 * atoi(ante)) + " | Rake 0\n\n").added;
      check(r == 1, "Testhand " + nr);
    }
    Analyzer B(K, book); B.start(th); while (B.running()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    Json j = Json::parse(B.status()); printf("  %s\n", B.status().c_str());
    check(j["open"].integer() == 0 && j["done"].integer() == 2 && j["failed"].integer() == 1, "unlösbare Hand hält die Auswertung nicht an");
  }
  printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad); return bad != 0;
}
