// Zip-Dateien entpacken (Deflate nach RFC 1951), ohne fremde Bibliothek.
#pragma once
#include "common.hpp"

namespace ps {

bool isZip(const std::string &data);
bool inflateRaw(const uint8_t *in, size_t n, std::string &out, size_t maxOut);
// Ruft f(Name, Inhalt) für jede Datei auf, auch in Zips innerhalb des Zips.
// Wirft bei beschädigten oder unvernünftig großen Archiven.
void readZip(const std::string &data, const std::function<void(const std::string &, const std::string &)> &f, int depth = 0);

} // namespace ps
