#include "platform.hpp"
#include "common.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#if defined(__x86_64__)
#include <cpuid.h>
#endif

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <pthread.h>
#include <sys/sysctl.h>
#endif
#endif

namespace ps {
namespace fs = std::filesystem;

static fs::path u8path(const std::string &s) {
  return fs::path(std::u8string(reinterpret_cast<const char8_t *>(s.data()), s.size()));
}
static std::string pathStr(const fs::path &p) {
  auto u = p.u8string();
  return std::string(reinterpret_cast<const char *>(u.data()), u.size());
}

// Große Blöcke kommen direkt vom System. Unter Linux dürfen sie Huge Pages
// nutzen, das spart viele TLB-Fehler.
static constexpr size_t BIG = 4u << 20;

void *bigAlloc(size_t bytes) {
  if (bytes >= BIG) {
#if defined(_WIN32)
    void *p = VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) throw std::bad_alloc();
    return p;
#else
    void *p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) throw std::bad_alloc();
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    madvise(p, bytes, MADV_HUGEPAGE);
#endif
    return p;
#endif
  }
  size_t n = (bytes + 63) & ~size_t(63);
  void *p = ::operator new(n, std::align_val_t(64));
  std::memset(p, 0, n);
  return p;
}

void bigFree(void *p, size_t bytes) {
  if (!p) return;
  if (bytes >= BIG) {
#if defined(_WIN32)
    VirtualFree(p, 0, MEM_RELEASE);
#else
    munmap(p, bytes);
#endif
    return;
  }
  ::operator delete(p, std::align_val_t(64));
}

int cpuThreads() {
  unsigned n = std::thread::hardware_concurrency();
  return n ? int(n) : 4;
}

int cpuCores() {
  const int logical = cpuThreads();
  int cores = 0;
#if defined(_WIN32)
  DWORD len = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
  std::vector<char> buf(len);
  if (len && GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()), &len))
    for (size_t p = 0; p + sizeof(DWORD) * 2 <= len;) {
      const auto *x = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(buf.data() + p);
      if (!x->Size) break;
      cores++; p += x->Size;
    }
#elif defined(__APPLE__)
  int v = 0; size_t sz = sizeof v;
  if (sysctlbyname("hw.physicalcpu", &v, &sz, nullptr, 0) == 0) cores = v;
#else
  std::vector<std::string> seen;
  for (int i = 0; i < 1024; i++) {
    std::ifstream f("/sys/devices/system/cpu/cpu" + std::to_string(i) + "/topology/thread_siblings_list");
    std::string s;
    if (!f || !std::getline(f, s)) { if (i >= logical) break; continue; }
    if (std::find(seen.begin(), seen.end(), s) == seen.end()) seen.push_back(s);
  }
  cores = int(seen.size());
#endif
  return cores > 0 ? std::min(cores, logical) : logical;
}

#if defined(__linux__)
static size_t memInfo(const char *key) {
  std::ifstream f("/proc/meminfo");
  std::string k; size_t v; std::string unit;
  while (f >> k >> v) {
    std::getline(f, unit);
    if (k == key) return v * 1024;
  }
  return 0;
}
#endif

size_t totalMemory() {
#if defined(_WIN32)
  MEMORYSTATUSEX m; m.dwLength = sizeof m; GlobalMemoryStatusEx(&m);
  return size_t(m.ullTotalPhys);
#elif defined(__APPLE__)
  uint64_t v = 0; size_t n = sizeof v; sysctlbyname("hw.memsize", &v, &n, nullptr, 0);
  return size_t(v);
#else
  return memInfo("MemTotal:");
#endif
}

size_t availableMemory() {
#if defined(_WIN32)
  MEMORYSTATUSEX m; m.dwLength = sizeof m; GlobalMemoryStatusEx(&m);
  return size_t(m.ullAvailPhys);
#elif defined(__APPLE__)
  vm_statistics64_data_t vm; mach_msg_type_number_t c = HOST_VM_INFO64_COUNT;
  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &c) != KERN_SUCCESS)
    return totalMemory() / 2;
  return (size_t(vm.free_count) + vm.inactive_count + vm.purgeable_count) * size_t(getpagesize());
#else
  return memInfo("MemAvailable:");
#endif
}

bool cpuHasAvx2() {
#if defined(__x86_64__)
  // Direkt gefragt: __builtin_cpu_supports meldet in Programmen, die mit Zig gebaut sind, immer nein.
  unsigned a, b, c, d;
  if (!__get_cpuid(1, &a, &b, &c, &d)) return false;
  for (int bit : {12, 22, 27, 28, 29}) if (!(c >> bit & 1)) return false; // FMA, MOVBE, OSXSAVE, AVX, F16C
  unsigned lo, hi;
  __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  if ((lo & 6) != 6) return false; // das System sichert die breiten Register nicht
  if (!__get_cpuid_count(7, 0, &a, &b, &c, &d) || !(b >> 3 & 1) || !(b >> 5 & 1) || !(b >> 8 & 1)) return false; // BMI1, AVX2, BMI2
  return __get_cpuid(0x80000001, &a, &b, &c, &d) && (c >> 5 & 1); // LZCNT
#else
  return false;
#endif
}

std::string cpuName() {
#if defined(__linux__)
  std::ifstream f("/proc/cpuinfo");
  std::string l;
  while (std::getline(f, l))
    if (l.rfind("model name", 0) == 0) { auto p = l.find(": "); if (p != std::string::npos) return l.substr(p + 2); }
  return "Unbekannt";
#elif defined(__APPLE__)
  char b[128] = {}; size_t n = sizeof b - 1;
  sysctlbyname("machdep.cpu.brand_string", b, &n, nullptr, 0);
  return b;
#elif defined(_WIN32)
  char b[128] = {}; DWORD n = sizeof b - 1;
  RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
               "ProcessorNameString", RRF_RT_REG_SZ, nullptr, b, &n);
  return b[0] ? b : "Unbekannt";
#else
  return "Unbekannt";
#endif
}

std::string osName() {
#if defined(_WIN32)
  return "Windows";
#elif defined(__APPLE__)
  return "macOS";
#else
  return "Linux";
#endif
}

std::string userDataDir(const std::string &app) {
  fs::path base;
#if defined(_WIN32)
  wchar_t *w = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &w)) && w) { base = w; CoTaskMemFree(w); }
  else if (const char *e = std::getenv("LOCALAPPDATA")) base = e;
#elif defined(__APPLE__)
  if (const char *h = std::getenv("HOME")) base = fs::path(h) / "Library" / "Application Support";
#else
  if (const char *x = std::getenv("XDG_DATA_HOME"); x && *x) base = x;
  else if (const char *h = std::getenv("HOME")) base = fs::path(h) / ".local" / "share";
#endif
  if (base.empty()) base = fs::current_path();
  base /= u8path(app);
  std::error_code ec;
  fs::create_directories(base, ec);
  return pathStr(base);
}

#if defined(__linux__)
static fs::path menuPath() {
  const char *x = std::getenv("XDG_DATA_HOME"), *h = std::getenv("HOME");
  if (x && *x) return fs::path(x) / "applications" / "pokersolver.desktop";
  return h && *h ? fs::path(h) / ".local/share/applications/pokersolver.desktop" : fs::path();
}
static std::string menuExec() { // Pfad nach den Regeln für .desktop-Dateien
  std::error_code ec; std::string o = "Exec=\"";
  for (char c : pathStr(fs::read_symlink("/proc/self/exe", ec))) { if (c == '"' || c == '`' || c == '$') o += "\\\\"; else if (c == '\\') o += "\\\\\\"; else if (c == '%') o += '%'; o += c; }
  return o + "\"\n";
}
int menuEntry() {
  const fs::path p = menuPath(); std::string t;
  return p.empty() ? -1 : readFile(pathStr(p), t) && t.find(menuExec()) != std::string::npos;
}
void setMenuEntry(bool on, const std::string &icon) {
  const fs::path p = menuPath(); std::error_code ec;
  if (p.empty()) throw std::runtime_error("Der Benutzerordner wurde nicht gefunden.");
  if (!on) { fs::remove(p, ec); return; }
  fs::create_directories(p.parent_path(), ec);
  if (!writeFile(pathStr(p), "[Desktop Entry]\nType=Application\nName=Pokersolver\nComment=Solver, Hand-Analyse und Trainer\n" + menuExec() + "Icon=" + icon + "\nTerminal=false\nCategories=Game;CardGame;\n")) throw std::runtime_error("Der Eintrag lässt sich nicht schreiben.");
  fs::permissions(p, fs::perms::owner_exec, fs::perm_options::add, ec);
}
#else
int menuEntry() { return -1; }
void setMenuEntry(bool, const std::string &) { throw std::runtime_error("Das geht nur unter Linux."); }
#endif

std::string exeDir() {
#if defined(_WIN32)
  wchar_t b[32768]; DWORD n = GetModuleFileNameW(nullptr, b, 32768);
  return pathStr(fs::path(std::wstring(b, n)).parent_path());
#elif defined(__APPLE__)
  char b[4096]; uint32_t n = sizeof b;
  if (_NSGetExecutablePath(b, &n) == 0) { std::error_code ec; return pathStr(fs::weakly_canonical(b, ec).parent_path()); }
  return ".";
#else
  std::error_code ec;
  auto p = fs::read_symlink("/proc/self/exe", ec);
  return ec ? "." : pathStr(p.parent_path());
#endif
}

bool openBrowser(const std::string &url) {
#if defined(_WIN32)
  return reinterpret_cast<intptr_t>(ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
#if defined(__APPLE__)
  const char *cmd = "open";
#else
  const char *cmd = "xdg-open";
#endif
  pid_t pid = fork();
  if (pid < 0) return false;
  if (pid == 0) {
    if (fork() == 0) { // Enkelprozess, damit kein Zombie bleibt
      setsid();
      if (!std::freopen("/dev/null", "w", stdout) || !std::freopen("/dev/null", "w", stderr)) _exit(127);
      execlp(cmd, cmd, url.c_str(), static_cast<char *>(nullptr));
      _exit(127);
    }
    _exit(0);
  }
  int st; waitpid(pid, &st, 0);
  return true;
#endif
}

void showError(const std::string &text) {
  std::fprintf(stderr, "%s\n", text.c_str());
#if defined(_WIN32)
  MessageBoxW(nullptr, u8path(text).wstring().c_str(), L"Pokersolver", MB_OK | MB_ICONERROR);
#elif defined(__APPLE__)
  if (isatty(2)) return;
  if (fork() == 0) { execlp("osascript", "osascript", "-e", "on run a", "-e", "display alert \"Pokersolver\" message (item 1 of a)", "-e", "end run", text.c_str(), static_cast<char *>(nullptr)); _exit(127); }
#endif
}

std::vector<std::string> programArgs(int argc, char **argv) {
  std::vector<std::string> v;
#if defined(_WIN32)
  (void)argc; (void)argv; int n = 0;
  if (wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n)) { for (int i = 1; i < n; i++) v.push_back(pathStr(fs::path(w[i]))); LocalFree(w); }
#else
  for (int i = 1; i < argc; i++) v.push_back(argv[i]);
#endif
  return v;
}

void lowerThreadPriority() {
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__APPLE__)
  pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
  setpriority(PRIO_PROCESS, 0, 10); // gilt unter Linux nur für diesen Thread
#endif
}

double nowSeconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
int64_t unixTime() {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool fileExists(const std::string &path) { std::error_code ec; return fs::exists(u8path(path), ec); }
bool makeDirs(const std::string &path) {
  std::error_code ec; fs::create_directories(u8path(path), ec); return !ec;
}
bool readFile(const std::string &path, std::string &out) {
  std::ifstream f(u8path(path), std::ios::binary);
  if (!f) return false;
  std::ostringstream ss; ss << f.rdbuf(); out = ss.str();
  return true;
}
bool writeFile(const std::string &path, const std::string &data) {
  auto p = u8path(path), tmp = u8path(path + ".neu");
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), std::streamsize(data.size()));
    if (!f) return false;
  }
  std::error_code ec; fs::rename(tmp, p, ec);
  if (ec) { fs::remove(p, ec); fs::rename(tmp, p, ec); }
  return !ec;
}
std::vector<std::string> listFiles(const std::string &dir, const std::string &suffix) {
  std::vector<std::string> out; std::error_code ec;
  for (auto &e : fs::directory_iterator(u8path(dir), ec)) {
    auto n = pathStr(e.path().filename());
    if (n.size() >= suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) out.push_back(n);
  }
  std::sort(out.begin(), out.end());
  return out;
}
fs::path toPath(const std::string &s) { return u8path(s); }
bool removeFile(const std::string &path) { std::error_code ec; return fs::remove(u8path(path), ec); }

} // namespace ps
