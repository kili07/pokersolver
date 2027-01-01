// Hände, Bewertungen und Ranges als JSON für die Oberfläche.
#pragma once
#include "json.hpp"
#include "review.hpp"

namespace ps {

const char *actionName(ActKind k);            // "fold", "check", "call", "bet", "raise"
void optionJson(JsonOut &o, const Option &x);
void decisionJson(JsonOut &o, const Decision &d);
std::string reviewJson(const HandReview &r);
std::string handJson(const Hand &h);          // alle Beträge in bb
// Ranges an einer Entscheidung: alle Hände mit Strategie und EV, dazu die Gegner
std::string quickRanges(const Quick &q, int node, int hero, const std::vector<std::string> &names);
std::string preflopRanges(const PreView &v, const std::string &heroName);
std::string preflopNodeJson(const Preflop &p, int node, const std::vector<int> &path);

} // namespace ps
