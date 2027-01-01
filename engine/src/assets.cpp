#include "assets.hpp"

namespace ps {
#include "assets.inc"

const Asset *findAsset(const std::string &path) {
  for (const Asset &a : ASSETS) if (a.path && path == a.path) return &a;
  return nullptr;
}
} // namespace ps
