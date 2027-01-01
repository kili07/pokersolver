// Gespielte Hände bewerten: vor dem Flop mit den Preflop-Lösungen, danach mit
// dem Schnell-Solver, immer mit den echten Einsätzen, Stacks und Ranges.
#pragma once
#include "hh.hpp"
#include "preflop.hpp"
#include "quick.hpp"
#include <condition_variable>

namespace ps {

struct ReviewSettings {
  float rake = 0.05f, rakeCap = 0;      // Anteil, Obergrenze in bb (0 = keine)
  float dropFrom = 30, drop = 1;        // Jackpot-Abzug in bb ab dieser Potgröße
  float open = 2.5f, openSb = 3.0f;     // übliche Größen am Tisch
  bool operator==(const ReviewSettings &) const = default;
};

enum Verdict { RIGHT = 0, CLOSE = 1, WRONG = 2, UNKNOWN = 3 };

struct Option {
  Act act;            // Beträge in bb; vor dem Flop Gesamteinsatz, danach Einsatz auf der Straße
  float ev = 0;       // bb, gerechnet ab dieser Entscheidung (Fold = 0)
  float freq = 0;     // so oft spielt es der Solver
  bool played = false;
};
struct Decision {
  int index = 0;      // Nummer der Aktion in Hand::acts
  int street = 0;
  std::string spot;   // Situation in Worten, Grundlage der Leak-Auswertung
  std::string group;  // grobe Gruppe
  std::vector<Option> options;
  int playedAt = -1, bestAt = -1;
  float loss = 0;     // verlorener EV in bb
  float limit = 0;    // erst ab diesem Verlust gilt der Zug als falsch
  int pass = 0;       // aus welcher Rechnung die Zahlen stammen
  float accuracy = 0; // Rechengenauigkeit an dieser Stelle in bb, 0 = nach errorLimit()
  float pot = 0, toCall = 0, stack = 0; // in bb zum Zeitpunkt der Entscheidung
  float put = 0;      // eigener Einsatz auf dieser Straße davor
  int made = -1, draw = -1; // Handkategorie (classify.hpp), nur nach dem Flop
  float equity = -1;  // eigene Hand gegen die geschätzten Ranges
  int players = 2;    // noch beteiligt, mit Hero
  bool ip = false;
  Verdict verdict = UNKNOWN;
  int quality = 1;    // 0 grob (viele Spieler), 1 schnell, 2 genau nachgerechnet
  std::string villain; // Position des wichtigsten Gegners
};
struct HandReview {
  std::vector<Decision> decisions;
  double net = 0, evNet = 0;  // Ergebnis in bb, wirklich und mit All-in-Equity
  double loss = 0, worst = 0;
  int flags = 0;
  int lastStreet = 0;         // letzte Straße, die Hero gesehen hat
  std::string note;           // Hinweis, wenn etwas nicht bewertet werden konnte
};
enum HandFlag { F_VPIP = 1, F_PFR = 2, F_3BET = 4, F_3BET_CHANCE = 8, F_FLOP = 16, F_SHOWDOWN = 32, F_WON_SD = 64, F_ALLIN = 128, F_WON = 256, F_STEAL = 512, F_STEAL_CHANCE = 1024, F_FOLD3 = 2048, F_FACED3 = 4096, F_CBET = 8192, F_CBET_CHANCE = 16384 };

// Preflop-Lösungen: im Speicher (die zuletzt benutzten), auf der Platte, sonst rechnen
class PreflopBook {
public:
  explicit PreflopBook(const std::string &dir) : dir_(dir) {}
  using Progress = std::function<bool(int, int)>;
  std::shared_ptr<const Preflop> get(const PfConfig &c, Pool &pool, const Progress &p = {});
  bool has(const PfConfig &c); // schon gerechnet?
  static PfConfig standard(int players, float stackBb, const ReviewSettings &s, float anteBb = 0, float sbBb = 0.5f);
  static float depthFor(float effectiveBb); // nächste gerechnete Stacktiefe

private:
  std::string fileOf(const PfConfig &c) const;
  struct Entry { std::shared_ptr<const Preflop> p; uint64_t used; };
  std::string dir_;
  std::mutex m_, solve_;
  uint64_t clock_ = 0;
  std::map<std::string, Entry> mem_;
};

// Welche Preflop-Lösungen braucht diese Hand? Je Entscheidung zählt der wirksame
// Stack gegen den wichtigsten Gegner. Leer = Hand nicht auswertbar.
std::vector<PfConfig> preflopConfigsFor(const Hand &h, const ReviewSettings &s);
struct ReviewEffort {
  int runs = 1000, rivers = 4, strength = 20, river = 50; // runs: Zahl der Lernschritte
  float exact = 0;                                        // letzter Anteil mit einzelnen Händen
  int evalRuns = 0;
  uint64_t salt = 0;  // andere Zufallszahlen, für Vergleiche
  int opinions = 3;   // so oft wird eine Hand höchstens gerechnet, wenn ein Zug nach einem Fehler aussieht
};
inline ReviewEffort fineEffort() { return {2200, 8, 30, 100, 0.4f, 0, 0, 1}; }

// Einblick in die Rechnung an jeder Entscheidung, für die genaue Ansicht einer Hand
using ClassRange = std::array<float, NCLASS>;
struct PreView { // eine Entscheidung vor dem Flop für alle Startklassen, EV mit Fold = 0
  std::vector<Act> actions;
  std::vector<ClassRange> freq, ev;
  ClassRange hero;
  std::vector<std::pair<std::string, ClassRange>> others;
};
struct ReviewHook {
  std::function<void(const Decision &, const PreView &)> pre;
  std::function<void(const Decision &, const Quick &, int node, int hero, const std::vector<std::string> &names)> post;
};
HandReview reviewHand(const Hand &h, PreflopBook &book, Pool &pool, const ReviewSettings &s, const ReviewEffort &e = {}, const ReviewHook *hook = nullptr);
void basicFacts(const Hand &h, HandReview &r); // Ergebnis, All-in-EV, Statistik-Merkmale (ohne Solver)
double rakePaid(const Hand &h); // Heros Anteil an Rake und Jackpot-Abzug in bb: so viel mehr hätte er ohne Abzug bekommen
float errorLimit(int street, float potBb);     // ab diesem Verlust gilt eine Entscheidung als falsch

// Bausteine, die auch das Übungsspiel nutzt
void judge(Decision &d);
void preflopSpot(Decision &d, const std::string &pos, int raises, int callers, int limpers, const std::string &raiser, bool heroOpened);
QuickConfig streetConfig(const std::vector<int> &board, std::vector<Range> ranges, std::vector<float> rem, float pot, int hero, float rake, float rakeCap, const ReviewEffort &e);
Decision quickDecision(const Quick &q, int node, int hero, int combo, const std::string &potName, bool aggressor, const std::vector<std::string> &names);
// Gewicht jeder Hand nach den gespielten Aktionen einer Straße
std::vector<Range> rangesAfter(Quick &q, const std::vector<int> &nodes, int end, int hero);
// Auf Höchstgewicht 1 bringen und Hände weglassen, die zusammen kaum ins Gewicht fallen
void trimRange(Range &r, int keep = -1);
const char *potTypeName(int raises);

} // namespace ps
