// Dateien der Oberfläche, beim Bauen ins Programm gepackt (tools/embed).
#pragma once
#include <cstddef>
#include <string>

namespace ps {
struct Asset { const char *path, *data; size_t size; };
const Asset *findAsset(const std::string &path);
} // namespace ps
