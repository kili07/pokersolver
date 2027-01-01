// Packt die Dateien der Oberfläche in eine Quelldatei: embed <web-ordner> <assets.inc>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
namespace fs = std::filesystem;

int main(int c, char **v) {
  if (c != 3) { std::fprintf(stderr, "embed <web-ordner> <assets.inc>\n"); return 2; }
  const fs::path root(v[1]); std::vector<fs::path> files;
  for (auto &e : fs::recursive_directory_iterator(root)) if (e.is_regular_file()) files.push_back(e.path());
  std::sort(files.begin(), files.end());
  std::string out = "// Erzeugt von tools/embed, nicht von Hand ändern\n", list; size_t total = 0;
  for (size_t i = 0; i < files.size(); i++) {
    std::ifstream f(files[i], std::ios::binary); const std::string s((std::istreambuf_iterator<char>(f)), {});
    if (!f && !f.eof()) { std::fprintf(stderr, "Nicht lesbar: %s\n", files[i].string().c_str()); return 1; }
    const std::string name = files[i].lexically_relative(root).generic_string(), id = "F" + std::to_string(i);
    out += "static const char " + id + "[] =\n\""; int col = 0; char b[8];
    for (unsigned char ch : s) {
      if (col > 110) { out += "\"\n\""; col = 0; }
      if (ch >= 32 && ch < 127 && ch != '"' && ch != '\\' && ch != '?') { out += char(ch); col++; }
      else { std::snprintf(b, sizeof b, "\\%03o", ch); out += b; col += 4; }
    }
    out += "\";\n"; list += "  {\"" + name + "\", " + id + ", " + std::to_string(s.size()) + "},\n"; total += s.size();
  }
  out += "static const Asset ASSETS[] = {\n" + list + "  {nullptr, nullptr, 0}};\n";
  std::ifstream old(v[2], std::ios::binary); const std::string before((std::istreambuf_iterator<char>(old)), {}); old.close();
  if (before != out) { std::ofstream o(v[2], std::ios::binary); o << out; if (!o) { std::fprintf(stderr, "Nicht schreibbar: %s\n", v[2]); return 1; } }
  std::printf("%zu Dateien, %zu KB\n", files.size(), total / 1024);
}
