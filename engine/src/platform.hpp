// Alles, was vom Betriebssystem abhängt.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ps {

int cpuThreads();                 // logische Kerne
int cpuCores();                   // echte Kerne, so rechnet es sich am schnellsten
size_t totalMemory();             // Bytes
size_t availableMemory();         // Bytes, Schätzung des Systems
bool cpuHasAvx2();                // AVX2 und FMA
std::string cpuName();
std::string osName();

std::string userDataDir(const std::string &app); // legt den Ordner an
std::string exeDir();
// Eintrag im Startmenü, nur unter Linux nötig. -1: hier nicht, 0: fehlt, 1: vorhanden und zeigt auf dieses Programm
int menuEntry();
void setMenuEntry(bool on, const std::string &icon); // icon: Pfad zum Bild
bool openBrowser(const std::string &url);
void showError(const std::string &text);  // als Fenster, wenn es keine Konsole gibt
std::vector<std::string> programArgs(int argc, char **argv); // immer UTF-8
void lowerThreadPriority();       // für Hintergrundarbeit
double nowSeconds();              // monotone Uhr
int64_t unixTime();
bool fileExists(const std::string &path);
bool makeDirs(const std::string &path);
bool readFile(const std::string &path, std::string &out);
bool writeFile(const std::string &path, const std::string &data); // ersetzt atomar
std::vector<std::string> listFiles(const std::string &dir, const std::string &suffix);
bool removeFile(const std::string &path);
std::filesystem::path toPath(const std::string &utf8);

} // namespace ps
