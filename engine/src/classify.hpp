// Handkategorien auf einem Board: fertige Hand und Draw, mit deutschen Namen.
#pragma once
#include "eval.hpp"

namespace ps {

enum Made : uint8_t { M_NOTHING, M_ACEHIGH, M_LOWPAIR, M_MIDPAIR, M_TOPPAIR_WEAK, M_TOPPAIR, M_OVERPAIR, M_TWOPAIR, M_TRIPS, M_SET, M_STRAIGHT, M_FLUSH, M_FULL, M_QUADS, M_SFLUSH, M_COUNT };
enum Draw : uint8_t { D_NONE, D_BACKDOOR, D_GUTSHOT, D_OESD, D_FLUSH, D_NUTFLUSH, D_COMBO, D_COUNT };
struct HandKind { Made made = M_NOTHING; Draw draw = D_NONE; };

HandKind classify(const std::vector<int> &board, int c1, int c2);
extern const char *const MADE_NAMES[M_COUNT];
extern const char *const DRAW_NAMES[D_COUNT];

// Beschreibung eines Flops für Auswertungen
struct Texture { int suits = 3; /* 1 = monoton, 2, 3 = Regenbogen */ bool paired = false; int high = 0; int gap = 0; /* Karten, die für eine Straße nötig sind */ };
Texture textureOf(const std::vector<int> &board);

} // namespace ps
