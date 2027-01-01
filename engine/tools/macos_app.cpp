// Macht aus zwei macOS-Programmen (Apple-Chip und Intel) eine App und packt sie als Zip:
// macos_app <arm64> <x86_64> <ziel.zip> <version> [symbol.icns]
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

static std::string readAll(const char *p) {
  std::ifstream f(p, std::ios::binary); if (!f) { std::fprintf(stderr, "Nicht lesbar: %s\n", p); std::exit(1); }
  return std::string((std::istreambuf_iterator<char>(f)), {});
}
static void be32(std::string &o, uint32_t v) { for (int k = 24; k >= 0; k -= 8) o += char(v >> k & 255); }
static void le(std::string &o, uint32_t v, int bytes) { for (int k = 0; k < bytes; k++) o += char(v >> (8 * k) & 255); }
static uint32_t crcOf(const std::string &s) {
  static uint32_t T[256]; if (!T[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; T[i] = c; }
  uint32_t c = ~0u; for (unsigned char x : s) c = T[(c ^ x) & 255] ^ (c >> 8); return ~c;
}

int main(int c, char **v) {
  if (c < 5) { std::fprintf(stderr, "macos_app <arm64> <x86_64> <ziel.zip> <version> [symbol.icns]\n"); return 2; }
  const std::string version = v[4], icon = c > 5 ? readAll(v[5]) : "";
  const std::string plist = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict>\n"
    "<key>CFBundleName</key><string>Pokersolver</string>\n<key>CFBundleDisplayName</key><string>Pokersolver</string>\n<key>CFBundleIdentifier</key><string>local.pokersolver</string>\n"
    "<key>CFBundleExecutable</key><string>Pokersolver</string>\n<key>CFBundlePackageType</key><string>APPL</string>\n<key>CFBundleVersion</key><string>" + version + "</string>\n<key>CFBundleShortVersionString</key><string>" + version + "</string>\n"
    + (icon.empty() ? "" : "<key>CFBundleIconFile</key><string>symbol</string>\n") +
    "<key>LSMinimumSystemVersion</key><string>12.0</string>\n<key>LSUIElement</key><true/>\n<key>NSHighResolutionCapable</key><true/>\n</dict></plist>\n";
  // Universelles Programm: Kopf, dann beide Teile auf 16 KB ausgerichtet
  const std::string part[2] = {readAll(v[1]), readAll(v[2])}; const uint32_t cpu[2] = {0x0100000C, 0x01000007}, sub[2] = {0, 3}, AL = 1 << 14;
  uint32_t at[2]; at[0] = AL; at[1] = uint32_t((AL + part[0].size() + AL - 1) / AL * AL);
  std::string fat; be32(fat, 0xCAFEBABE); be32(fat, 2);
  for (int k = 0; k < 2; k++) { be32(fat, cpu[k]); be32(fat, sub[k]); be32(fat, at[k]); be32(fat, uint32_t(part[k].size())); be32(fat, 14); }
  for (int k = 0; k < 2; k++) { fat.resize(at[k], '\0'); fat += part[k]; }
  struct File { std::string name, data; uint32_t mode; };
  std::vector<File> files = {{"Pokersolver.app/", "", 040755}, {"Pokersolver.app/Contents/", "", 040755}, {"Pokersolver.app/Contents/Info.plist", plist, 0100644}, {"Pokersolver.app/Contents/PkgInfo", "APPL????", 0100644}, {"Pokersolver.app/Contents/MacOS/", "", 040755}, {"Pokersolver.app/Contents/MacOS/Pokersolver", fat, 0100755}};
  if (!icon.empty()) { files.push_back({"Pokersolver.app/Contents/Resources/", "", 040755}); files.push_back({"Pokersolver.app/Contents/Resources/symbol.icns", icon, 0100644}); }
  std::string zip, dir;
  for (auto &f : files) { // ohne Kompression, mit Unix-Rechten
    const uint32_t crc = crcOf(f.data), size = uint32_t(f.data.size()), off = uint32_t(zip.size());
    auto common = [&](std::string &o) { le(o, 20, 2); le(o, 0, 2); le(o, 0, 2); le(o, 0, 2); le(o, 0x5A21, 2); le(o, crc, 4); le(o, size, 4); le(o, size, 4); le(o, uint32_t(f.name.size()), 2); le(o, 0, 2); };
    le(zip, 0x04034b50, 4); common(zip); zip += f.name; zip += f.data;
    le(dir, 0x02014b50, 4); le(dir, 3 << 8 | 20, 2); common(dir); le(dir, 0, 2); le(dir, 0, 2); le(dir, 0, 2); le(dir, f.mode << 16 | (f.data.empty() && f.name.back() == '/' ? 0x10 : 0), 4); le(dir, off, 4); dir += f.name;
  }
  const uint32_t start = uint32_t(zip.size()); zip += dir;
  le(zip, 0x06054b50, 4); le(zip, 0, 4); le(zip, uint32_t(files.size()), 2); le(zip, uint32_t(files.size()), 2); le(zip, uint32_t(dir.size()), 4); le(zip, start, 4); le(zip, 0, 2);
  std::ofstream o(v[3], std::ios::binary); o << zip; if (!o) { std::fprintf(stderr, "Nicht schreibbar: %s\n", v[3]); return 1; }
  std::printf("fertig: %s\n", v[3]); return 0;
}
