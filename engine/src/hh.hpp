// Handverläufe lesen: GGPoker, PokerStars, Winamax, 888poker, PartyPoker,
// WPN (ACR), Ignition/Bovada. Ergebnis ist für alle Räume gleich.
#pragma once
#include "cards.hpp"

namespace ps {

enum class HAct : uint8_t { Ante, SmallBlind, BigBlind, Straddle, DeadBlind, Fold, Check, Call, Bet, Raise };

struct HAction {
  uint8_t street = 0; // 0 vor dem Flop, 1 Flop, 2 Turn, 3 River
  uint8_t player = 0; // Index in Hand::players
  HAct act = HAct::Fold;
  bool allin = false;
  double add = 0; // Chips, die jetzt dazukommen
  double to = 0;  // Beitrag auf dieser Straße danach (ohne Ante)
};

struct HPlayer {
  std::string name;
  int seat = 0;
  double stack = 0;       // zu Beginn der Hand
  int cards[2] = {-1, -1};
  std::string pos;        // BTN, SB, BB, UTG, HJ, CO ...
  int order = 0;          // Handlungsreihenfolge vor dem Flop (0 = zuerst)
  double put = 0;         // insgesamt eingezahlt, nach Rückgabe
  double won = 0;         // aus dem Pot erhalten
  double extra = 0;       // Cashout und Ähnliches
  bool folded = false;
  int foldStreet = -1;
  double net() const { return won - put + extra; }
};

struct Hand {
  std::string room, id, table, game, currency;
  std::string raw;
  int64_t time = 0;       // Sekunden, wie in der Datei angegeben (ohne Zeitzone)
  bool tournament = false;
  std::string tourney;    // Turniernummer
  double sb = 0, bb = 0, ante = 0;
  int maxSeats = 0, button = 0;
  std::vector<HPlayer> players;
  int hero = -1;
  std::vector<HAction> acts;
  std::vector<int> board;              // erster Durchlauf
  std::vector<std::vector<int>> more;  // weitere Durchläufe (Run it twice)
  double pot = 0, rake = 0, jackpot = 0; // rake: alle Abzüge außer Jackpot
  bool ok = true;         // Pot und Auszahlungen passen zusammen
  std::string note;       // Grund, wenn nicht
};

struct ParseStats {
  int hands = 0, skipped = 0, broken = 0;
  std::map<std::string, int> rooms, reasons;
};

// Ruft f für jede gelesene Hand auf
void parseHands(const std::string &text, ParseStats &st, const std::function<void(Hand &&)> &f);
// Eine einzelne Hand (roher Text); wirft bei Fehlern
Hand parseHand(const std::string &raw);
const char *posName(int orderFromButton, int players); // 0 = BTN, 1 = SB, 2 = BB, ...

} // namespace ps
