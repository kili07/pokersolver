#include "hh.hpp"
#include <ctime>

namespace ps {

using sv = std::string_view;

static bool starts(sv s, sv p) { return s.size() >= p.size() && s.substr(0, p.size()) == p; }
static bool has(sv s, sv p) { return s.find(p) != sv::npos; }
static sv trim(sv s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}
static std::string lower(sv s) { std::string o(s); for (char &c : o) c = char(std::tolower(static_cast<unsigned char>(c))); return o; }

// Liest die nächste Zahl ab i, z. B. "$1,234.50", "0.02€", "1 500"
static bool number(sv s, size_t &i, double &v) {
  while (i < s.size() && !(s[i] >= '0' && s[i] <= '9') && !(s[i] == '.' && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9')) i++;
  if (i >= s.size()) return false;
  std::string t;
  while (i < s.size()) {
    char c = s[i];
    if ((c >= '0' && c <= '9') || c == '.') t += c;
    else if (c == ',' && i + 3 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])) && std::isdigit(static_cast<unsigned char>(s[i + 2])) && std::isdigit(static_cast<unsigned char>(s[i + 3]))) {}
    else if (c == ',' && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]))) t += '.'; // Dezimalkomma
    else break;
    i++;
  }
  while (!t.empty() && t.back() == '.') t.pop_back();
  v = std::strtod(t.c_str(), nullptr);
  return true;
}
static bool firstNumber(sv s, double &v) { size_t i = 0; return number(s, i, v); }

static bool isDigit(char c) { return c >= '0' && c <= '9'; }

// 888 und PartyPoker schreiben Beträge je nach Sprache: 1,234.50 oder 1.234,50 oder 1 234,50.
// Hier fallen Punkt und Leerzeichen als Tausendertrenner weg, in Klammern und in der Zeile mit den Blinds.
static std::string plainAmounts(std::string t) {
  for (const char *x : {"\xC2\xA0", "\xE2\x80\xAF"}) { const size_t n = std::strlen(x); for (size_t i = 0; (i = t.find(x, i)) != std::string::npos; i++) t.replace(i, n, " "); }
  std::vector<std::pair<size_t, size_t>> zone;
  for (size_t a = 0; a < t.size();) {
    size_t e = t.find('\n', a); if (e == std::string::npos) e = t.size();
    const sv l = sv(t).substr(a, e - a);
    if (const size_t k = l.find(" Blinds "); k != sv::npos) zone.push_back({a, a + k});
    for (size_t i = 0; i < l.size(); i++) {
      if (l[i] != '(' && l[i] != '[') continue;
      const size_t z = l.find(l[i] == '(' ? ')' : ']', i); if (z == sv::npos) break;
      bool num = false, word = false; // Karten und Wörter enthalten Kleinbuchstaben, Beträge nicht
      for (size_t k = i + 1; k < z; k++) { num |= isDigit(l[k]); word |= l[k] >= 'a' && l[k] <= 'z'; }
      if (num && !word) zone.push_back({a + i, a + z});
      i = z;
    }
    a = e + 1;
  }
  auto group = [&](size_t i, char c) { return t[i] == c && i && isDigit(t[i - 1]) && i + 3 < t.size() && isDigit(t[i + 1]) && isDigit(t[i + 2]) && isDigit(t[i + 3]) && !(i + 4 < t.size() && isDigit(t[i + 4])); };
  int dot3 = 0, dot = 0;
  for (auto [a, b] : zone) for (size_t i = a; i < b; i++) if (t[i] == '.' && i && isDigit(t[i - 1]) && isDigit(t[i + 1])) (group(i, '.') ? dot3 : dot)++;
  std::string out; size_t z = 0;
  for (size_t i = 0; i < t.size(); i++) {
    while (z < zone.size() && zone[z].second <= i) z++;
    if (z < zone.size() && i >= zone[z].first && (group(i, ' ') || (dot3 && !dot && group(i, '.')))) continue;
    out += t[i];
  }
  return out;
}

// WPN schrieb bis 2019 "Player X raises (0.06)". Hier in die heutige Schreibweise gebracht.
static std::string wpnOld(sv t) {
  std::string out, when, card, who; size_t i = 0;
  while (i < t.size()) {
    size_t e = t.find('\n', i); if (e == sv::npos) e = t.size();
    sv l = trim(t.substr(i, e - i)); i = e + 1;
    if (l.empty()) continue;
    if (starts(l, "Game started at:")) { when = std::string(trim(l.substr(16))); continue; }
    if (starts(l, "Game ID:")) { // Game ID: 123 0.01/0.02 (PRR) Tisch (Hold'em)
      sv r = trim(l.substr(8)); const size_t a = r.find(' '); const std::string id(r.substr(0, a)); r = a == sv::npos ? sv() : trim(r.substr(a));
      const size_t b = r.find(' '); const std::string stakes(r.substr(0, b)); r = b == sv::npos ? sv() : trim(r.substr(b));
      const size_t k = r.rfind('('); const sv name = trim(r.substr(0, k));
      const bool mtt = name.empty() || starts(name, "PMS_") || has(name, ", Table "); // nur am Namen zu erkennen
      out += "Hand #" + id + " - " + (mtt ? "Tournament - " : "") + std::string(k == sv::npos ? r : r.substr(k)) + " - " + stakes + " - " + when + "\nTable '" + std::string(name) + "'\n";
      continue;
    }
    if (starts(l, "---")) { if (has(l, "Summary")) out += "*** SUMMARY ***\n"; continue; }
    if (starts(l, "*Player ")) l.remove_prefix(1);
    if (starts(l, "Player ")) {
      l.remove_prefix(7);
      if (has(l, " received a card")) continue;
      if (const size_t k = l.find(" received card: ["); k != sv::npos) {
        const std::string n(l.substr(0, k)), c(l.substr(k + 17, l.find(']', k + 17) - k - 17));
        if (n == who) out += "Dealt to " + n + " [" + card + " " + c + "]\n"; else { who = n; card = c; }
        continue;
      }
    }
    out += std::string(l) + "\n";
  }
  return out;
}

// Karten in eckigen Klammern ab Position from; liest alle Klammergruppen
static std::vector<int> cardsIn(sv s, bool lastGroupOnly = false) {
  std::vector<int> out;
  size_t i = 0;
  while ((i = s.find('[', i)) != sv::npos) {
    size_t e = s.find(']', i);
    if (e == sv::npos) break;
    std::vector<int> g;
    sv t = s.substr(i + 1, e - i - 1);
    for (size_t k = 0; k < t.size(); k++) {
      if (t[k] == ' ' || t[k] == ',') continue;
      int r = -1;
      if (t[k] == '1' && k + 1 < t.size() && t[k + 1] == '0') { r = 8; k++; } else r = parseRank(t[k]);
      int u = k + 1 < t.size() ? parseSuit(t[k + 1]) : -1;
      if (r < 0 || u < 0) { g.clear(); break; }
      g.push_back(mkCard(r, u)); k++;
    }
    if (lastGroupOnly) { if (!g.empty()) out = g; } else out.insert(out.end(), g.begin(), g.end());
    i = e + 1;
  }
  return out;
}

static int64_t toUnix(int Y, int M, int D, int h, int m, int s) {
  // Tage seit 1970 ohne Zeitzone
  int y = Y - (M <= 2), era = y / 400; unsigned yoe = unsigned(y - era * 400), doy = unsigned((153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1), doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t(era) * 146097 + int64_t(doe) - 719468) * 86400 + h * 3600 + m * 60 + s;
}
static int64_t findTime(sv s) { // 2026/08/22 20:01:22, 2020-01-01 12:00:00 oder 2016/8/8 9:26:41
  for (size_t i = 0; i + 15 < s.size(); i++) {
    if (!(s[i] == '2' && s[i + 1] == '0') || !(s[i + 4] == '/' || s[i + 4] == '-') || (i && std::isdigit(static_cast<unsigned char>(s[i - 1])))) continue;
    int Y, M, D, h = 0, m = 0, c = 0;
    if (std::sscanf(std::string(s.substr(i, 20)).c_str(), "%d%*c%d%*c%d %d:%d:%d", &Y, &M, &D, &h, &m, &c) >= 5) return toUnix(Y, M, D, h, m, c);
  }
  return 0;
}

const char *posName(int k, int n) {
  if (n == 2) return k == 0 ? "BTN" : "BB";
  if (k == 0) return "BTN";
  if (k == 1) return "SB";
  if (k == 2) return "BB";
  // Sitze zwischen BB und Button, vom Button aus rückwärts benannt
  int back = n - k; // 1 = CO, 2 = HJ, 3 = LJ ...
  int mid = n - 3;  // Zahl dieser Sitze
  if (back == 1) return "CO";
  if (back == 2 && mid >= 3) return "HJ";
  if (back == 2) return "UTG";
  if (back == 3 && mid >= 5) return "LJ";
  int front = k - 3; // 0 = erster nach dem BB
  static const char *F[] = {"UTG", "UTG1", "UTG2", "UTG3", "UTG4"};
  return F[std::min(front, 4)];
}

static bool isStart(sv l) {
  return starts(l, "Poker Hand #") || (starts(l, "PokerStars") && (has(l, "Hand #") || has(l, "Game #"))) || starts(l, "Winamax Poker - ") ||
         (starts(l, "*****") && has(l, "Hand History")) || ((starts(l, "Ignition") || starts(l, "Bovada") || starts(l, "Bodog")) && has(l, " Hand #")) ||
         (starts(l, "Hand #") && has(l, " - ")) || starts(l, "Game Hand #") || starts(l, "Game ID:");
}

static std::string between(sv s, sv a, sv b) {
  size_t i = s.find(a);
  if (i == sv::npos) return "";
  i += a.size();
  size_t e = b.empty() ? s.size() : s.find(b, i);
  return std::string(s.substr(i, e == sv::npos ? sv::npos : e - i));
}

struct Reader {
  explicit Reader(Hand &x) : h(x) {}
  Hand &h;
  std::vector<sv> lines;
  std::vector<double> street;  // Beitrag je Spieler auf dieser Straße
  std::vector<double> left;
  int cur = 0;
  bool summary = false, showdown = false, dealt = false, cashed = false;
  double cap = 0; // höchster Einsatz an Cap-Tischen
  std::vector<double> sumWon; // Gewinn laut Zusammenfassung, falls oben keine Auszahlung steht
  double maxTo = 0;
  std::vector<int> byLen; // Spieler nach Namenslänge, längster zuerst
  bool sawAction = false;

  int findPlayer(sv l, size_t &after) const {
    for (int p : byLen) {
      const std::string &n = h.players[p].name;
      if (!starts(l, n)) continue;
      if (l.size() > n.size() && l[n.size()] != ':' && l[n.size()] != ' ') continue;
      after = n.size();
      return p;
    }
    return -1;
  }

  void pay(int p, HAct a, double add, bool allin, bool counts = true) {
    add = std::min(add, left[p]);
    if (add < 0) add = 0;
    left[p] -= add; h.players[p].put += add;
    HAction x; x.street = uint8_t(cur); x.player = uint8_t(p); x.act = a; x.add = add;
    if (counts) street[p] += add;
    x.to = street[p];
    x.allin = allin || left[p] <= 1e-9;
    maxTo = std::max(maxTo, street[p]);
    h.acts.push_back(x);
  }

  void header() {
    sv l = lines[0];
    if (starts(l, "Poker Hand #")) {
      h.room = "GGPoker"; h.id = between(l, "#", ":");
      cash(l);
    } else if (starts(l, "PokerStars")) {
      h.room = "PokerStars"; h.id = between(l, "#", ":"); cash(l);
    } else if (starts(l, "Winamax")) {
      h.room = "Winamax"; h.id = between(l, "HandId: #", " "); cash(l);
      h.tournament = has(l, "Tournament");
    } else if (starts(l, "Ignition") || starts(l, "Bovada") || starts(l, "Bodog")) {
      h.room = "Ignition"; h.id = between(l, "#", " "); h.table = between(l, "TBL#", " ");
      if (!h.id.empty() && h.id.back() == ':') h.id.pop_back();
      while (!h.table.empty() && h.table.back() == ',') h.table.pop_back();
      h.time = findTime(l); h.game = std::string(l); level(l); // Turniere nennen die Blinds hier
      h.tournament = has(l, "Tournament") || has(l, "TURNIER");
    } else if (starts(l, "Hand #") || starts(l, "Game Hand #")) {
      h.room = "WPN"; h.id = between(l, "#", " "); cash(l); h.tournament = h.tournament || has(l, "Tournament - ");
      size_t i = l.find('/');
      if (i != sv::npos && h.sb == 0) blinds(l, i);
    } else {
      h.room = has(l, "888") || has(l, "Pacific") || has(l, "Cassava") ? "888poker" : "PartyPoker";
      h.id = between(l, "Game ", " ");
      for (size_t k = 1; k < std::min<size_t>(lines.size(), 4); k++) {
        sv m = lines[k];
        if (h.game.empty() && has(lower(m), "hold")) {
          h.game = std::string(m);
          if (const size_t i = m.find('/'); i != sv::npos) blinds(m, i);
          int D, M, Y, a, b, c; size_t st = m.find("***");
          if (st != sv::npos && std::sscanf(std::string(m.substr(st + 3)).c_str(), "%d %d %d %d:%d:%d", &D, &M, &Y, &a, &b, &c) == 6) h.time = toUnix(Y, M, D, a, b, c);
          else partyTime(m);
          if (has(m, "Tourney") || has(m, "Trny") || has(m, "Buy-in")) h.tournament = true;
          tourneyId(m, "Tournament #"); tourneyId(m, "Trny:");
        }
        if (starts(m, "Tournament")) { h.tournament = true; tourneyId(m, "Tournament #"); }
        if (starts(m, "Table ")) {
          sv t = m.substr(6);
          for (sv x : {"(Real Money)", "( Real Money )", "(Play Money)", "( Play Money )"}) t = t.substr(0, t.find(x));
          h.table = std::string(trim(t));
        }
      }
      if (h.game.empty()) h.game = lines.size() > 1 ? std::string(lines[1]) : "";
      if (h.room == "PartyPoker" && has(lower(h.game), "hold") && !has(h.game, "NL ") && !has(h.game, "(NL)")) throw std::runtime_error("kein No Limit");
    }
    std::string g = lower(h.game);
    if (has(g, "omaha") || has(g, "plo") || has(g, "short deck") || has(g, "shortdeck") || has(g, "six plus") || has(g, "6+") || has(g, "double hold") || has(g, "stud") || has(g, "razz") || has(g, "draw") || has(g, "badugi")) throw std::runtime_error("kein Hold'em");
    if (!has(g, "hold")) throw std::runtime_error("Spielart nicht erkannt");
    if (has(g, "pot limit") || has(g, "fixed limit") || (has(g, " limit") && !has(g, "no limit") && !has(g, "nolimit"))) throw std::runtime_error("kein No Limit");
  }
  void tourneyId(sv m, sv key) {
    size_t k = m.find(key); if (k == sv::npos) return;
    k += key.size(); while (k < m.size() && m[k] == ' ') k++;
    size_t e = k; while (e < m.size() && isDigit(m[e])) e++;
    if (e > k) h.tourney = std::string(m.substr(k, e - k));
  }
  void partyTime(sv m) { // Wednesday, January 01, 12:00:00 CET 2020 oder Mon Apr 26 20:17:29 EDT 2021
    static const char *MN[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    for (int i = 0; i < 12; i++) {
      size_t k = m.find(MN[i]);
      if (k == sv::npos) continue;
      int D = 1, a = 0, b = 0, c = 0, Y = 2000;
      std::string t(m.substr(k + std::strlen(MN[i])));
      if (std::sscanf(t.c_str(), " %d, %d:%d:%d", &D, &a, &b, &c) < 4) continue; // "May 04 12:00:14" sieht gleich aus
      if (t.size() >= 4) Y = std::atoi(t.substr(t.find_last_not_of(" \r") - 3, 4).c_str());
      h.time = toUnix(Y, i + 1, D, a, b, c);
      return;
    }
    for (int i = 0; i < 12; i++) {
      const size_t k = m.find(" " + std::string(MN[i]).substr(0, 3) + " "); int D, a, b, c;
      if (k == sv::npos || std::sscanf(std::string(m.substr(k + 5)).c_str(), "%d %d:%d:%d", &D, &a, &b, &c) < 4) continue;
      h.time = toUnix(std::atoi(std::string(m.substr(m.size() - 4)).c_str()), i + 1, D, a, b, c);
      return;
    }
  }
  void blinds(sv l, size_t slash) {
    // Zahl links und rechts vom Schrägstrich
    size_t a = slash;
    while (a > 0 && (std::isdigit(static_cast<unsigned char>(l[a - 1])) || l[a - 1] == '.' || l[a - 1] == ',')) a--;
    if (a == slash) { while (a > 0 && l[a - 1] != ' ' && l[a - 1] != '(') a--; }
    double x = 0, y = 0; size_t i = a, j = slash + 1;
    if (!number(l.substr(0, slash), i, x) || !number(l, j, y)) return;
    h.sb = x; h.bb = y;
    money(l);
  }
  void money(sv l) { for (const char *c : {"€", "£", "$", "¥"}) if (has(l, c)) { h.currency = c; return; } }
  void cash(sv l) {
    h.game = std::string(l);
    h.time = findTime(l);
    if (has(l, "Tournament #")) {
      h.tournament = true;
      size_t k = l.find("Tournament #") + 12, e = k;
      while (e < l.size() && std::isdigit(static_cast<unsigned char>(l[e]))) e++;
      h.tourney = std::string(l.substr(k, e - k));
    }
    level(l);
  }
  // letzte Klammer mit Schrägstrich sind die Blinds: (0.01/0.02), Level5(100/200), (3/10/20), Blinds-Antes(400/800 -25)
  void level(sv l) {
    size_t best = sv::npos;
    for (size_t i = 0; i < l.size(); i++) if (l[i] == '(') {
      size_t e = l.find(')', i); if (e == sv::npos) break;
      sv t = l.substr(i + 1, e - i - 1);
      const size_t q = t.find('/'); if (q == sv::npos) continue;
      if (std::any_of(t.begin(), t.begin() + long(q), isDigit) && std::any_of(t.begin() + long(q), t.end(), isDigit)) best = i;
    }
    if (best == sv::npos) return;
    sv t = l.substr(best + 1, l.find(')', best) - best - 1);
    std::vector<double> v; size_t i = 0; double x;
    while (number(t, i, x)) v.push_back(x);
    if (v.size() >= 3 && has(t, "Cap")) { cap = v[2]; v.resize(2); } // ($0.25/$0.50 - $10 Cap - USD): mehr als das kann niemand setzen
    if (v.size() == 3 && h.room == "Winamax") { h.ante = v[0]; h.sb = v[1]; h.bb = v[2]; }
    else if (v.size() >= 2) { h.sb = v[0]; h.bb = v[1]; if (v.size() >= 3) h.ante = v[2]; }
    money(t);
  }

  void seatLine(sv l) { // Seat 1: name ($2.00 in chips)
    size_t c = l.find(':');
    if (c == sv::npos) return;
    HPlayer p; p.seat = std::atoi(std::string(l.substr(5, c - 5)).c_str());
    sv r = trim(l.substr(c + 1));
    size_t cut = has(r, " in chips") ? r.rfind('(', r.find(" in chips")) : r.rfind('(');
    // "(...) is sitting out" oder Kopfgeld in einer zweiten Klammer: Klammer mit Zahl suchen
    if (cut == sv::npos) return;
    sv in = r.substr(cut + 1);
    double st = 0;
    if (!firstNumber(in, st)) return;
    p.stack = st; p.name = std::string(trim(r.substr(0, cut)));
    size_t me = p.name.find(" [ME]");
    bool isMe = me != std::string::npos;
    if (isMe) p.name = std::string(trim(sv(p.name).substr(0, me)));
    if (has(r.substr(cut), "sitting out") && h.room != "GGPoker") sittingOut.push_back(p.name);
    for (auto &q : h.players) if (q.name == p.name) return;
    h.players.push_back(p);
    if (isMe) h.hero = int(h.players.size()) - 1;
  }
  std::vector<std::string> sittingOut;

  void prepare() {
    int n = int(h.players.size());
    street.assign(n, 0); sumWon.assign(n, 0); left.resize(n);
    byLen.resize(n);
    for (int i = 0; i < n; i++) { left[i] = h.players[i].stack; byLen[i] = i; }
    std::sort(byLen.begin(), byLen.end(), [&](int a, int b) { return h.players[a].name.size() > h.players[b].name.size(); });
  }

  // Nicht mitgegangener Teil des letzten Einsatzes. Manche Räume schreiben keine Zeile dazu.
  std::vector<std::pair<int, double>> excess;
  bool sawUncalled = false;
  void noteExcess() {
    int top = -1; double a = 0, b = 0;
    for (size_t p = 0; p < street.size(); p++) { if (street[p] > a) { b = a; a = street[p]; top = int(p); } else b = std::max(b, street[p]); }
    if (top >= 0 && a - b > 1e-9) excess.push_back({top, a - b});
  }
  void newStreet(int s) {
    if (s == cur) return;
    noteExcess();
    cur = s; std::fill(street.begin(), street.end(), 0.0); maxTo = 0;
  }

  bool marker(sv l) {
    if (!starts(l, "**")) return false;
    std::string u = lower(l);
    bool second = has(u, "second") || has(u, "2nd") || has(u, "third") || has(u, "3rd");
    if (has(u, "summary")) { summary = h.room != "888poker"; showdown = true; return true; }
    if (has(u, "show down") || has(u, "showdown")) { showdown = true; return true; }
    if (has(u, "ante/blinds")) return true;
    if (has(u, "hole cards") || has(u, "down cards") || has(u, "pre-flop")) { if (!dealt && h.room == "PartyPoker") silentBlinds(); dealt = true; return true; }
    int s = has(u, "flop") ? 1 : has(u, "turn") ? 2 : has(u, "river") ? 3 : 0;
    if (!s) return true;
    auto c = cardsIn(l);
    if (h.room == "888poker" || h.room == "PartyPoker") { auto b = h.board; b.insert(b.end(), c.begin(), c.end()); c = b; }
    if (int(c.size()) != s + 2) { auto last = cardsIn(l, true); auto b = second && !h.more.empty() ? h.more.back() : h.board; if (int(last.size()) == (s == 1 ? 3 : 1)) { b.resize(std::min<size_t>(b.size(), size_t(s == 1 ? 0 : s + 1))); b.insert(b.end(), last.begin(), last.end()); c = b; } }
    if (int(c.size()) != s + 2) throw std::runtime_error("Board nicht lesbar");
    if (second) {
      int k = has(u, "third") || has(u, "3rd") ? 1 : 0;
      while (int(h.more.size()) <= k) h.more.push_back(h.board);
      h.more[k] = c;
      return true;
    }
    h.board = c;
    newStreet(s);
    return true;
  }

  // PartyPoker nennt in älteren Turnieren die Blinds nur als Stufe. Dann zahlen sie die Plätze hinter dem Button.
  void silentBlinds() {
    for (auto &a : h.acts) if (a.act == HAct::SmallBlind || a.act == HAct::BigBlind) return;
    const int n = int(h.players.size());
    if (h.bb <= 0 || h.button <= 0) return;
    std::vector<int> o(n); for (int i = 0; i < n; i++) o[i] = i;
    std::sort(o.begin(), o.end(), [&](int a, int b) { return h.players[a].seat < h.players[b].seat; });
    int b = -1; for (int i = 0; i < n; i++) if (h.players[o[i]].seat <= h.button) b = i;
    if (b < 0) b = n - 1;
    const int sb = n == 2 ? b : (b + 1) % n;
    pay(o[sb], HAct::SmallBlind, h.sb, false); pay(o[(sb + 1) % n], HAct::BigBlind, h.bb, false);
  }

  void action(int p, sv r) {
    HPlayer &P = h.players[p];
    std::string u = lower(r);
    double x = 0, y = 0; size_t i = 0;
    bool n1 = number(u, i, x), n2 = false;
    size_t to = u.find(" to ");
    if (to != std::string::npos) { size_t k = to; n2 = number(u, k, y); }
    const bool allin = has(u, "all-in") || has(u, "all in");
    if (starts(u, "has small blind") || starts(u, "has big blind")) { if (n1) pay(p, u[4] == 's' ? HAct::SmallBlind : HAct::BigBlind, x, allin); return; }
    if (starts(u, "posts") || starts(u, "small blind") || starts(u, "big blind") || starts(u, "straddle") || starts(u, "ante") || starts(u, "posts chip")) {
      if (!n1) return;
      if (has(u, "ante") && !has(u, "blind")) { pay(p, HAct::Ante, x, allin, false); h.ante = std::max(h.ante, x); return; }
      if (has(u, "straddle")) { pay(p, HAct::Straddle, x, allin); return; }
      if (has(u, "small & big") || has(u, "small and big") || has(u, "big & small") || has(u, "dead") || (has(u, "[") && n1 && has(u, " + "))) {
        // toter Small Blind zählt nicht als Einsatz
        double live = std::min(x, h.bb), dead = x - live;
        if (has(u, " + ") && number(u, i, y)) { live = std::max(x, y); dead = std::min(x, y); }
        if (has(u, "dead") && x <= h.sb + 1e-9) { pay(p, HAct::DeadBlind, x, allin, false); return; }
        if (dead > 0) pay(p, HAct::DeadBlind, dead, allin, false);
        pay(p, HAct::BigBlind, live, allin);
        return;
      }
      if (has(u, "small blind")) { pay(p, HAct::SmallBlind, x, allin); return; }
      pay(p, HAct::BigBlind, x, allin);
      return;
    }
    if (starts(u, "folds") || starts(u, "fold")) {
      if (P.folded) return;
      P.folded = true; P.foldStreet = cur;
      HAction a; a.street = uint8_t(cur); a.player = uint8_t(p); a.act = HAct::Fold; a.to = street[p];
      h.acts.push_back(a);
      auto c = cardsIn(r); if (c.size() == 2 && P.cards[0] < 0) { P.cards[0] = c[0]; P.cards[1] = c[1]; }
      sawAction = true;
      return;
    }
    if (starts(u, "checks") || starts(u, "check")) {
      HAction a; a.street = uint8_t(cur); a.player = uint8_t(p); a.act = HAct::Check; a.to = street[p];
      h.acts.push_back(a); sawAction = true;
      return;
    }
    if (starts(u, "calls") || starts(u, "call")) { pay(p, HAct::Call, n1 ? x : std::max(0.0, maxTo - street[p]), allin); sawAction = true; return; }
    if (starts(u, "bets") || starts(u, "bet ")) { if (n1) pay(p, maxTo > 0 ? HAct::Raise : HAct::Bet, x, allin); sawAction = true; return; }
    if (starts(u, "raises") || starts(u, "raise ")) {
      double add = n2 ? y - street[p] : x;
      pay(p, HAct::Raise, add, allin); sawAction = true;
      return;
    }
    if (starts(u, "all-in") || starts(u, "allin") || starts(u, "caps") || starts(u, "is all-in") || starts(u, "goes all")) { // Ignition: All-in $x | All-in(raise) $x to $y
      if (!n1) { // nur der Hinweis zur letzten Aktion
        if (h.room == "PartyPoker") for (size_t k = h.acts.size(); k-- > 0;) if (h.acts[k].player == p) { h.acts[k].allin = true; break; }
        return;
      }
      if (!dealt && h.room == "Ignition") { // der Blind war schon das letzte Geld
        const bool small = starts(lower(P.name), "small") || (starts(lower(P.name), "dealer") && h.players.size() == 2);
        pay(p, small ? HAct::SmallBlind : HAct::BigBlind, x, true); return;
      }
      double add = n2 ? y - street[p] : x, t = street[p] + add;
      pay(p, t > maxTo + 1e-9 ? (maxTo > 0 ? HAct::Raise : HAct::Bet) : HAct::Call, add, true); sawAction = true;
      return;
    }
    if (starts(u, "shows") || starts(u, "showed") || starts(u, "mucks") || starts(u, "mucked") || starts(u, "card dealt") || starts(u, "does not show") || starts(u, "doesn't show")) {
      auto c = cardsIn(r);
      if (c.size() == 2 && P.cards[0] < 0) { P.cards[0] = c[0]; P.cards[1] = c[1]; }
      return;
    }
    if (starts(u, "collected") || starts(u, "wins") || starts(u, "won") || starts(u, "hand result") || starts(u, "gets")) { if (n1) P.won += x; return; }
    if (starts(u, "return uncalled")) { if (n1) giveBack(p, x); return; }
    if (has(u, "cashout")) {
      if (has(u, "pays") && n1) P.extra -= x;
      else if ((has(u, "receives") || has(u, "gets")) && n1) P.extra += x;
      return;
    }
  }
  void giveBack(int p, double x) {
    sawUncalled = true;
    HPlayer &P = h.players[p];
    P.put -= x; left[p] += x; street[p] = std::max(0.0, street[p] - x);
  }

  void run() {
    header();
    size_t i = 1;
    for (; i < lines.size(); i++) {
      sv l = lines[i];
      if (starts(l, "Table")) {
        size_t q = l.find('\''), e = q == sv::npos ? q : l.rfind('\'');
        if (q != sv::npos && e > q) h.table = std::string(l.substr(q + 1, e - q - 1));
      }
      if (size_t b = l.find("Seat #"); b != sv::npos && has(l, "button")) h.button = std::atoi(std::string(l.substr(b + 6)).c_str());
      if (const size_t b = l.find("Seat "); b != sv::npos && has(l, "is the button") && isDigit(l[b + 5])) { h.button = std::atoi(std::string(l.substr(b + 5)).c_str()); continue; }
      if (starts(l, "Table Info:")) { // Ignition: Stakes: $1-$2
        if (const size_t k = l.find("Stakes: "); k != sv::npos && h.bb <= 0) { size_t j = k; double x, y; if (number(l, j, x) && number(l, j, y)) { h.sb = x; h.bb = y; } }
        continue;
      }
      if (starts(l, "Total number of players")) { if (const size_t k = l.find('/'); k != sv::npos) h.maxSeats = std::atoi(std::string(l.substr(k + 1)).c_str()); continue; }
      if (h.room == "WPN" && h.table.empty() && has(l, "-max Seat #")) { sv t = l.substr(0, l.find("-max Seat #")); h.table = std::string(trim(t.substr(0, t.rfind(' ')))); }
      if (size_t m = l.find("-max"); m != sv::npos && m > 0) { size_t a = m; while (a > 0 && std::isdigit(static_cast<unsigned char>(l[a - 1]))) a--; h.maxSeats = std::atoi(std::string(l.substr(a, m - a)).c_str()); }
      else if (size_t m2 = l.find(" Max"); m2 != sv::npos && m2 > 0 && std::isdigit(static_cast<unsigned char>(l[m2 - 1])) && h.maxSeats == 0) h.maxSeats = l[m2 - 1] - '0';
      if ((starts(l, "Seat ") || starts(l, "seat ")) && l.size() > 6 && isDigit(l[5]) && has(l, "(")) { seatLine(l); continue; }
      if (!h.players.empty() && !starts(l, "Seat ") && !starts(l, "Table")) break;
    }
    if (h.players.size() < 2) throw std::runtime_error("keine Spieler gefunden");
    prepare();
    for (; i < lines.size(); i++) {
      sv l = lines[i];
      if (l.empty()) continue;
      if (h.room == "Ignition" && l == lines[i - 1]) continue; // manche Dateien enthalten Zeilen doppelt
      if (marker(l)) continue;
      if (h.room == "PartyPoker" && !dealt && starts(l, "Blinds")) { level(l); continue; }
      if (summary) { sumLine(l); continue; }
      if (starts(l, "Dealt to ")) {
        size_t a; int p = findPlayer(l.substr(9), a);
        auto c = cardsIn(l);
        if (p >= 0 && c.size() == 2) { h.players[p].cards[0] = c[0]; h.players[p].cards[1] = c[1]; if (h.hero < 0) h.hero = p; }
        continue;
      }
      if (starts(l, "Uncalled bet")) {
        double x = 0; firstNumber(l, x);
        size_t k = l.find("returned to ");
        if (k != sv::npos) { size_t a; int p = findPlayer(l.substr(k + 12), a); if (p >= 0) giveBack(p, x); }
        continue;
      }
      size_t a = 0;
      int p = findPlayer(l, a);
      if (p < 0) {
        if (h.room == "PartyPoker" && (has(l, " posts big blind") || has(l, " posts small blind"))) throw std::runtime_error("Spieler ohne Platz und Stack");
        continue;
      }
      sv r = trim(l.substr(a));
      if (starts(r, "[ME]")) { r = trim(r.substr(4)); if (h.hero < 0) h.hero = p; }
      if (starts(r, ":")) r = trim(r.substr(1));
      if (starts(lower(r), "set dealer")) { h.button = h.players[p].seat; continue; }
      if (starts(lower(r), "card dealt")) {
        auto c = cardsIn(r);
        if (c.size() == 2) { h.players[p].cards[0] = c[0]; h.players[p].cards[1] = c[1]; }
        continue;
      }
      action(p, r);
      if (h.room == "PartyPoker" && has(r, " wins ")) // zwei Gewinner in einer Zeile
        for (size_t q = 0; q < h.players.size(); q++) { const std::string w = "." + h.players[q].name; const size_t k = r.find(w + " wins "); if (k != sv::npos) action(int(q), trim(r.substr(k + w.size()))); }
    }
    finish();
  }

  void sumLine(sv l) {
    auto part = [&](sv key) { size_t k = l.find(key); double v = 0; if (k == sv::npos) return 0.0; size_t j = k + key.size(); number(l, j, v); return v; };
    if (starts(l, "Total pot") || starts(l, "Pot:")) {
      size_t j = 0; double x;
      if (number(l, j, x)) h.pot = j < l.size() && l[j] == 'k' ? 0 : x; // Winamax rundet große Pots: 3.37k
      if (!has(l, "No rake")) h.rake = part("Rake") + part("Fortune") + part("Bingo") + part("Tax");
      h.jackpot = part("Jackpot") + part("JP Fee") + part("JP fee");
      return;
    }
    if (h.room == "PartyPoker") { // Main Pot: $7.13 Side Pot 1: $2 Rake: $0.37, danach je Spieler: X balance $1, bet $1, collected $2, net +$1[ 8h, 3d ]
      if (starts(l, "Main Pot")) { h.pot = 0; for (size_t k = 0; (k = l.find("Pot", k)) != sv::npos; k++) { size_t j = l.find(':', k); double x; if (j != sv::npos && number(l, j, x)) h.pot += x; } h.rake = part("Rake:"); return; }
      size_t a; const int p = findPlayer(l, a); if (p < 0) return;
      cashed |= has(l, "Cashed out");
      if (has(l, " collected ")) h.players[p].won += part(" collected ");
      if (const auto c = cardsIn(l); c.size() >= 2 && h.players[p].cards[0] < 0) { h.players[p].cards[0] = c[0]; h.players[p].cards[1] = c[1]; }
      return;
    }
    if (h.room == "WPN" && !starts(l, "Seat ")) { // altes Format: X shows: One pair [Kd Qh]. Bets: 5. Collects: 10. Wins: 5.
      size_t a; const int p = findPlayer(l, a); if (p < 0) return;
      h.players[p].won += part("Collects:");
      if (const auto c = cardsIn(l); c.size() >= 2 && h.players[p].cards[0] < 0) { h.players[p].cards[0] = c[0]; h.players[p].cards[1] = c[1]; }
      return;
    }
    if (starts(l, "Seat ")) { // Karten aus der Zusammenfassung
      size_t c = l.find(": "); if (c == sv::npos) return;
      size_t a; int p = findPlayer(l.substr(c + 2), a);
      if (p < 0) return;
      if (const size_t w = l.find(" won "); w != sv::npos) { size_t j = w; double x; if (number(l, j, x)) sumWon[p] = x; }
      auto cs = cardsIn(l);
      if (cs.size() >= 2 && h.players[p].cards[0] < 0) { h.players[p].cards[0] = cs[0]; h.players[p].cards[1] = cs[1]; }
      return;
    }
  }

  void finish() {
    noteExcess();
    if (cap > 0) for (auto &p : h.players) p.stack = std::min(p.stack, cap);
    double all = 0, got = 0; // alles Eingezahlte, alles Ausgezahlte
    for (auto &p : h.players) { all += p.put; got += p.won; }
    if (got <= 0) for (size_t p = 0; p < h.players.size(); p++) { h.players[p].won = sumWon[p]; got += sumWon[p]; }
    if (!sawUncalled && !excess.empty()) {
      double E = 0; for (auto &e : excess) E += e.second;
      const double tol = 0.011 + 0.01 * all, fee = h.rake + h.jackpot;
      const bool back = fee > 0 || h.tournament ? std::fabs(all - E - got - fee) < std::fabs(all - got - fee) : got < all - E + tol;
      for (auto &e : excess) { // nicht enthalten: abziehen. Im Gewinn enthalten: auf beiden Seiten abziehen
        if (!back && h.players[e.first].won < e.second) continue;
        h.players[e.first].put -= e.second; if (!back) h.players[e.first].won -= e.second;
      }
    }
    // Nicht beteiligte Spieler entfernen (setzen aus)
    std::vector<bool> act(h.players.size(), false);
    for (auto &a : h.acts) act[a.player] = true;
    std::vector<int> map(h.players.size(), -1);
    std::vector<HPlayer> keep;
    for (size_t p = 0; p < h.players.size(); p++) if (act[p] || (h.players[p].cards[0] >= 0) || h.players[p].won > 0) { map[p] = int(keep.size()); keep.push_back(h.players[p]); }
    for (auto &a : h.acts) a.player = uint8_t(map[a.player]);
    h.hero = h.hero >= 0 ? map[h.hero] : -1;
    h.players.swap(keep);
    const int n = int(h.players.size());
    if (n < 2) throw std::runtime_error("weniger als zwei Spieler");
    if (n > 10) throw std::runtime_error("zu viele Spieler");
    if (!sawAction) throw std::runtime_error("keine Aktionen");
    if (h.room == "WPN" && h.sb > 0) // im alten Format steht Limit nur indirekt da: der Big Blind ist dann der halbe Einsatz
      for (auto &a : h.acts) if (a.act == HAct::BigBlind && !a.allin && std::fabs(a.add * 2 - h.bb) < 1e-9 * h.bb) throw std::runtime_error("kein No Limit");
    if (h.bb <= 0) { // Ignition nennt die Blinds nur in den Aktionen
      for (auto &a : h.acts) { if (a.act == HAct::SmallBlind) h.sb = std::max(h.sb, a.add); if (a.act == HAct::BigBlind) h.bb = std::max(h.bb, a.add); }
      if (h.bb > 0 && h.bb <= h.sb) h.bb = 2 * h.sb; // der Big Blind war mit weniger all-in
      if (h.bb <= 0) throw std::runtime_error("Blinds nicht gefunden");
    }
    // Sitzordnung ab Button
    std::vector<int> o(n); for (int i = 0; i < n; i++) o[i] = i;
    std::sort(o.begin(), o.end(), [&](int a, int b) { return h.players[a].seat < h.players[b].seat; });
    // Der Button kann auf einem leeren Platz liegen: dann zählt der Platz davor als Button
    int sbP = -1, bbP = -1;
    for (auto &a : h.acts) { if (a.act == HAct::SmallBlind && sbP < 0) sbP = a.player; if (a.act == HAct::BigBlind && bbP < 0) bbP = a.player; }
    int b = -1;
    for (int i = 0; i < n; i++) if (h.players[o[i]].seat <= h.button) b = i;
    if (b < 0) b = n - 1;
    int bi = b;
    if (n > 2 && bbP >= 0) { // der BB sitzt zwei Plätze hinter dem Button, auch bei fehlendem SB
      int ib = int(std::find(o.begin(), o.end(), bbP) - o.begin());
      if (sbP >= 0) { int is = int(std::find(o.begin(), o.end(), sbP) - o.begin()); if ((is + 1) % n == ib) bi = (is - 1 + n) % n; }
    } else if (n == 2 && bbP >= 0) bi = int(std::find(o.begin(), o.end(), bbP) - o.begin()) ^ 1;
    for (int k = 0; k < n; k++) {
      HPlayer &p = h.players[o[(bi + k) % n]];
      p.pos = posName(k, n);
      p.order = n == 2 ? k : (k + n - 3) % n; // UTG zuerst, BB zuletzt
    }
    if (h.maxSeats == 0) h.maxSeats = n <= 2 ? 2 : n <= 6 ? 6 : 9;
    double put = 0, won = 0;
    for (auto &p : h.players) { put += p.put; won += p.won; }
    const double tol = std::max(0.02, 0.02 * h.bb) + (h.tournament ? 1 : 0);
    if (h.pot <= 0) h.pot = put;
    if (h.rake <= 0 && h.room != "GGPoker" && h.room != "PokerStars" && put > won) h.rake = put - won;
    auto near = [&](double a, double b) { return std::fabs(a - b) <= tol; };
    // Winamax, WPN und PartyPoker nennen den Pot ohne Rake, WPN mit dem nicht mitgegangenen Einsatz
    if (near(put, h.pot + h.rake + h.jackpot) || near(all, h.pot) || near(all, h.pot + h.rake + h.jackpot)) h.pot = put;
    if (!near(put, h.pot)) { h.ok = false; h.note = "Summe der Einsätze passt nicht zum Pot"; }
    else if (won <= 0 && put > tol) { h.ok = false; h.note = "keine Auszahlung gefunden"; }
    else if (!cashed && (std::fabs(put - won - h.rake - h.jackpot) > tol * (1 + double(h.more.size())) || (h.rake > 0.3 * put && h.rake > 4 * h.bb))) { h.ok = false; h.note = "Auszahlung passt nicht zum Pot"; }
  }
};

Hand parseHand(const std::string &raw) {
  Hand h;
  h.raw = raw;
  Reader r{h};
  sv t = h.raw;
  if (starts(t, "\xEF\xBB\xBF")) t.remove_prefix(3);
  std::string plain; // für manche Räume zuerst vereinheitlichen, h.raw bleibt wie in der Datei
  if (starts(trim(t), "Game started at:") || starts(trim(t), "Game ID:")) t = plain = wpnOld(t);
  else if (starts(trim(t), "*****")) t = plain = plainAmounts(std::string(t));
  size_t i = 0;
  while (i <= t.size()) {
    size_t e = t.find('\n', i);
    if (e == sv::npos) e = t.size();
    sv l = trim(t.substr(i, e - i));
    if (!l.empty()) r.lines.push_back(l);
    i = e + 1;
  }
  if (r.lines.empty()) throw std::runtime_error("leer");
  r.run();
  return h;
}

void parseHands(const std::string &text, ParseStats &st, const std::function<void(Hand &&)> &f) {
  sv t = text;
  std::string conv;
  if (t.size() > 2 && ((static_cast<unsigned char>(t[0]) == 0xFF && static_cast<unsigned char>(t[1]) == 0xFE) || (t[1] == 0 && t[3] == 0))) {
    // UTF-16LE, z. B. aus manchen Exporten
    size_t i = static_cast<unsigned char>(t[0]) == 0xFF ? 2 : 0;
    for (; i + 1 < t.size(); i += 2) {
      unsigned c = static_cast<unsigned char>(t[i]) | (static_cast<unsigned char>(t[i + 1]) << 8);
      if (c < 0x80) conv += char(c); else if (c < 0x800) { conv += char(0xC0 | (c >> 6)); conv += char(0x80 | (c & 63)); } else { conv += char(0xE0 | (c >> 12)); conv += char(0x80 | ((c >> 6) & 63)); conv += char(0x80 | (c & 63)); }
    }
    t = conv;
  }
  if (starts(t, "\xEF\xBB\xBF")) t.remove_prefix(3);
  std::vector<size_t> begin;
  size_t i = 0, before = sv::npos;
  while (i < t.size()) {
    size_t e = t.find('\n', i);
    if (e == sv::npos) e = t.size();
    sv l = trim(t.substr(i, e - i));
    if (starts(l, "\xEF\xBB\xBF")) l.remove_prefix(3);
    if (isStart(l)) begin.push_back(starts(l, "Game ID:") && before != sv::npos ? before : i);
    if (!l.empty()) before = starts(l, "Game started at:") ? i : sv::npos;
    i = e + 1;
  }
  for (size_t k = 0; k < begin.size(); k++) {
    size_t e = k + 1 < begin.size() ? begin[k + 1] : t.size();
    std::string raw(trim(t.substr(begin[k], e - begin[k])));
    while (!raw.empty() && (raw.back() == '\n' || raw.back() == '\r' || raw.back() == ' ')) raw.pop_back();
    try {
      Hand h = parseHand(raw);
      st.hands++; st.rooms[h.room]++;
      if (!h.ok) { st.broken++; st.reasons[h.note]++; }
      f(std::move(h));
    } catch (const std::exception &x) { st.skipped++; st.reasons[x.what()]++; }
  }
}

} // namespace ps
