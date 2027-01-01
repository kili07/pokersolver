// Datenbank (SQLite): Hände, Bewertungen, Übungskarten, Antworten, Einstellungen.
#pragma once
#include "http.hpp"
#include "json.hpp"
#include "review.hpp"

struct sqlite3;
struct sqlite3_stmt;

namespace ps {

class Db {
public:
  explicit Db(const std::string &file);
  ~Db();
  Db(const Db &) = delete;
  void exec(const char *sql);
  class Stmt {
  public:
    Stmt(Db &d, const std::string &sql);
    ~Stmt();
    Stmt(const Stmt &) = delete;
    Stmt &b(int64_t v); Stmt &b(int v) { return b(int64_t(v)); }
    Stmt &b(double v); Stmt &b(const std::string &v); Stmt &b(const char *v) { return b(std::string(v)); }
    bool row();          // nächste Zeile, wirft bei Fehlern
    void run() { while (row()) {} reset(); }
    void reset();
    int64_t i(int c) const; double d(int c) const; std::string s(int c) const; bool null(int c) const;
  private:
    sqlite3 *db_; sqlite3_stmt *s_ = nullptr; int n_ = 0;
  };
  int64_t lastId() const; int changes() const;
private:
  sqlite3 *db_ = nullptr;
};

class Store {
public:
  explicit Store(const std::string &file);

  std::string setting(const std::string &key, const std::string &def = "");
  void setSetting(const std::string &key, const std::string &value);
  ReviewSettings reviewSettings();

  struct ImportResult { int added = 0, known = 0, skipped = 0, broken = 0, noHero = 0; std::map<std::string, int> rooms, reasons; };
  ImportResult import(const std::string &text);
  void noteImport(const std::string &name, const ImportResult &r);

  // Abfragen als JSON. Die Filter kommen direkt aus der Adresse (siehe where()).
  std::string overview();
  std::string hands(const HttpRequest &q);
  std::string stats(const HttpRequest &q);
  std::string graph(const HttpRequest &q);
  std::string leaks(const HttpRequest &q);
  std::string filters();
  bool hand(int64_t id, Hand &h, std::string &review, bool &star);
  void star(int64_t id, bool on);
  void removeHands(const HttpRequest &q); // nur mit Filter "alle" = 1 oder bestimmter Hand

  // Analyse
  struct Group { std::string key; int count; int64_t sample; };
  std::vector<Group> openGroups();
  std::vector<int64_t> openHands(const std::string &group, int limit);
  std::string raw(int64_t id);
  struct Reviewed { int64_t id; HandReview r; std::string json; };
  void saveReviews(const std::vector<Reviewed> &v);
  int openCount();
  int totalCount();
  void resetReviews(bool all); // alles oder nur Hände mit Fehlern neu bewerten

  // Üben
  struct Card { int64_t id, hand; int idx; int64_t due; double ease; int interval, reps, lapses; std::string spot; double loss; };
  std::vector<Card> dueCards(int limit, const std::string &group);
  std::string practice();         // Stand der Karten und der letzten Antworten
  void answerCard(int64_t id, int grade); // 0 falsch, 1 knapp, 2 richtig
  void noteAnswer(const std::string &kind, const std::string &group, const std::string &spot, double loss, double pot, int verdict, const std::string &hand);

  // Kleine benannte Sammlungen (Ranges, Spots, Preflop-Einstellungen)
  std::string items(const std::string &kind);
  void saveItem(const std::string &kind, const std::string &name, const std::string &data);
  void removeItem(const std::string &kind, const std::string &name);

private:
  struct Where { std::string sql; std::vector<std::pair<int, std::string>> args; std::vector<double> nums; };
  static Where where(const HttpRequest &q);
  static void bind(Db::Stmt &s, const Where &w);
  void fillRake(); // Hände aus Versionen vor 1.2.0 nachtragen
  std::recursive_mutex mx_;
  Db db_;
  bool rakeFilled_ = false;
};

std::string groupKey(const Hand &h);

} // namespace ps
