#include "rt.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
Config cfg;
static std::recursive_mutex g_logm;
void rlog(const char* f, ...) {
  std::lock_guard<std::recursive_mutex> l(g_logm);
  static const auto t0 = std::chrono::steady_clock::now(); static const bool ts = getenv("STAMP"); if (ts) fprintf(stderr, "[%6.1f] ", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); fputc('\n', stderr); fflush(stderr);
}
void fatal(const char* f, ...) {
  va_list a; va_start(a, f); char b[2048]; vsnprintf(b, sizeof b, f, a); va_end(a);
  rlog("FATAL: %s", b); std::_Exit(3);
}
std::unordered_map<std::string, Shim>& shims() { static std::unordered_map<std::string, Shim> s; return s; }
struct Entry { std::string name; Shim fn; std::atomic<u32> n{0}; };
static Entry* g_e[65536]; static std::atomic<u32> g_n{0}; static std::mutex g_m;
static std::unordered_map<std::string, u64> g_named;
u64 thunk_new(const std::string& label, Shim s) {
  u32 i = g_n++; if (i >= 65536) fatal("out of thunks");
  g_e[i] = new Entry; g_e[i]->name = label; g_e[i]->fn = std::move(s);
  return host_thunk(i);
}
void thunk_reserve(u32 n) { g_n = n; }  // the first n belong to the modules' imports
void thunk_set(u32 i, const std::string& label, Shim s) { g_e[i] = new Entry; g_e[i]->name = label; g_e[i]->fn = std::move(s); std::lock_guard<std::mutex> l(g_m); g_named.emplace(label, host_thunk(i)); }  // a later look-up by name gets the same address
const std::string& thunk_name(u32 i) { return g_e[i]->name; }
u64 thunk_named(const std::string& n) {
  std::lock_guard<std::mutex> l(g_m);
  auto it = g_named.find(n); if (it != g_named.end()) return it->second;
  auto s = shims().find(n);
  if (s == shims().end()) return g_named[n] = thunk_new(n, [n](Ctx*) { fatal("missing function %s", n.c_str()); });
  return g_named[n] = thunk_new(n, s->second);
}
static thread_local u64 t_ret; u64 rt_caller() { return t_ret; }
void cheat_hook(Ctx* c, u32 id);
extern "C" void rt_hostcall(Ctx* c, u32 i) {
  if (i >= 0x10000) { cheat_hook(c, i - 0x10000); return; }
  t_ret = *(u64*)c->gpr[4];
  Entry& e = *g_e[i];
  if (cfg.count) e.n++; else if (cfg.trace && e.n++ < 3) rlog("call %s(%llx, %llx, %llx, %llx)", e.name.c_str(), c->gpr[1], c->gpr[2], c->gpr[8], c->gpr[9]);
  e.fn(c);
}
void thunk_stats() { std::vector<std::pair<u32, std::string>> v; for (u32 i = 0; i < g_n; i++) if (g_e[i] && g_e[i]->n) v.push_back({g_e[i]->n, g_e[i]->name}); std::sort(v.rbegin(), v.rend()); std::string s; for (size_t i = 0; i < v.size() && i < 40; i++) s += " " + v[i].second + ":" + std::to_string(v[i].first); rlog("calls%s", s.c_str()); }
