// Places the translated modules in memory, starts them the way Windows would, and calls into them.
#include "guest.h"
#include <algorithm>
#include <mutex>
#include <set>
Recomp g_rec; u64 g_retAddr; static u32* g_table; static u8* g_code; static const u64 B = Recomp::BASE, EXE = B + Recomp::THUNKS - 0x10000; static u8* g_peb;
struct GMod { const Module* m; u64 base; std::u16string path; int tls = -1; std::vector<std::string> deps; int state = 0; };  // state: 1 starting, 2 started
static std::vector<GMod> g_mods; static std::recursive_mutex g_lm; static std::vector<GMod*> g_order; static u32 g_ntls;
u64 steam_proc(const std::string& n); u64 second_proc(const char*, u64); u64 host_thunk(u32 i) { return B + Recomp::THUNKS + 16 * (u64)i; }
const Module* mod_at(u64 va) { for (auto& m : g_rec.mods) if (va - B >= m.rva && va - B < m.rva + m.size) return &m; return nullptr; }
u64 guest_code(u64 va) { u64 o = va - B; u32 t = o < Recomp::SPAN ? g_table[o] : 0; return t ? (u64)g_code + t : 0; }

// ---- threads
static void tlsBlock(GThread* t, GMod& g) { const u64* d = (const u64*)(B + g.m->tls); size_t n = d[1] - d[0], z = *(const u32*)(d + 4); u8* p = (u8*)calloc(1, n + z + 16); p = (u8*)(((u64)p + 15) & ~15ull); memcpy(p, (void*)d[0], n); t->tls[g.tls] = p; }
void gthread_init(GThread* t, size_t stack) {
  memset(t, 0, sizeof *t); stack = (std::max<size_t>(stack, 1 << 20) + 65535) & ~size_t(65535); t->stack = (u64)os_vm(nullptr, stack, true, 4); t->teb = (u8*)os_vm(nullptr, 65536, true, 4); if (!t->stack || !t->teb) fatal("no memory for a thread"); t->stackEnd = t->stack + stack;
  u64* e = (u64*)t->teb; e[1] = t->stackEnd; e[2] = t->stack; e[6] = (u64)e; e[8] = 1000; e[9] = os_tid(); e[11] = (u64)t->tls; e[12] = (u64)g_peb; *(u64*)(t->teb + 0x1478) = t->stack; for (auto& g : g_mods) if (g.tls >= 0) tlsBlock(t, g);
  Ctx& c = t->c; c.teb = (u64)e; c.imageBase = B; c.codeBase = (u64)g_code; c.table = (u64)g_table; c.gpr[4] = t->stackEnd - 256;
  extern u64 g_hostcallAddr, g_trapAddr; c.hostcall = g_hostcallAddr; c.trap = g_trapAddr; extern u32* cheat_flags(); c.hookOn = (u64)cheat_flags();
}
void gthread_free(GThread* t) { for (auto*& p : t->tls) p = nullptr; os_vm_free((void*)t->stack, t->stackEnd - t->stack); os_vm_free(t->teb, 65536); delete t; }
struct Owner { GThread* t = nullptr; ~Owner() { if (t) { host_tls() = nullptr; extern void host_gone(GThread*); host_gone(t); gthread_free(t); } } };
GThread* gself() { GThread*& t = host_tls(); if (!t) { static thread_local Owner o; GThread* n = new GThread; WThread* w = wself(); gthread_init(n, w->stack); o.t = t = n; extern void host_new(GThread*, WThread*); host_new(n, w); } return t; }

u64 guest_call_ex(Context* cons, u64 va, std::initializer_list<u64> a) {
  GThread* t = gself(); Ctx& c = t->c; u64 code = guest_code(va); if (!code) fatal("call to %llx, which is not code", (unsigned long long)va);
  Seg s; s.prev = (Seg*)c.seg; s.first = !s.prev; s.hostSp = c.hostSp; s.segBase = c.segBase; s.regs = c; s.cons = cons;
  size_t n = a.size(); u64 sp = (c.gpr[4] - 64 - 8 * (n > 4 ? n - 4 : 0)) & ~15ull; if (sp < t->stack + 4096) fatal("guest stack is full"); static const int R[4] = {1, 2, 8, 9}; size_t i = 0; for (u64 x : a) { if (i < 4) c.gpr[R[i]] = x; else *(u64*)(sp + 8 * i) = x; i++; }
  sp -= 8; *(u64*)sp = g_retAddr; c.gpr[4] = s.entryRsp = sp; c.seg = (u64)&s; host_enter(&c, code); u64 r = c.gpr[0]; c = s.regs; return r;
}
u64 guest_call(u64 va, std::initializer_list<u64> a) { return guest_call_ex(nullptr, va, a); }
extern "C" void rt_trap(Ctx* c, u64 va) {
  u64 o = va - B; std::string s; if (c) { u64 t[16]; Context k; (void)k; u64* sp = (u64*)c->gpr[4]; int n = 0; for (int i = 0; i < 400 && n < 12; i++) if (mod_at(sp[i]) && guest_code(sp[i])) { char b[24]; snprintf(b, 24, " %llx", (unsigned long long)(sp[i] - B)); s += b; n++; } (void)t; }
  if (o < Recomp::THUNKS) { u8* p = (u8*)va; fatal("no translation at guest %llx (bytes %02x %02x %02x %02x), stack%s", (unsigned long long)o, p[0], p[1], p[2], p[3], s.c_str()); } fatal("jump to bad address %llx, stack%s", (unsigned long long)va, s.c_str());
}

// ---- modules
static std::string low(std::string s) { for (auto& c : s) c = (char)tolower(c); return s; }
static std::string base(std::string p) { size_t k = p.find_last_of("/\\"); p = low(k == p.npos ? p : p.substr(k + 1)); return p.find('.') == p.npos ? p + ".dll" : p; }
static const u64 FAKE = 0x7F0000000000; static std::vector<std::string> g_sys;
static u64 sysMod(const std::string& n) { for (size_t i = 0; i < g_sys.size(); i++) if (g_sys[i] == n) return FAKE + i * 65536; g_sys.push_back(n); return FAKE + (g_sys.size() - 1) * 65536; }
static bool isSys(u64 m) { return m >= FAKE && m < FAKE + g_sys.size() * 65536; }
static void notify(GMod& g, u32 why) { if (g.m->tls) if (u64 cb = ((const u64*)(B + g.m->tls))[3]) for (u64* p = (u64*)cb; *p; p++) guest_call(*p, {g.base, why, 0}); if (g.m->entry != g.m->rva) { u64 ok = guest_call(B + g.m->entry, {g.base, why, 0}); if (why == 1 && !(u32)ok) fatal("%s refused to start", g.m->name.c_str()); } }
static void startMod(GMod& g) {
  if (g.state) return; g.state = 1; for (auto& d : g.deps) for (auto& o : g_mods) if (o.m->name == d) startMod(o); rlog("starting %s", g.m->name.c_str()); u64 t = os_nanos(); notify(g, 1); g.state = 2; g_order.push_back(&g); rlog("started %s in %.2f s", g.m->name.c_str(), (os_nanos() - t) / 1e9);
}
static u64 load(const std::u16string& w) {
  std::lock_guard<std::recursive_mutex> l(g_lm); std::string n = base(to8(w)); for (auto& g : g_mods) if (g.m->name == n) { startMod(g); os_err(0); return g.base; } if (n.find("steam_api") == 0) return sysMod(n); if (w.find(u"G:\\") == 0 || w.find(u"G:/") == 0) { os_err(126); return 0; }
  if (n.rfind("api-ms-win-appmodel", 0) == 0 || n.rfind("xinput9", 0) == 0 || n == "d3d12.dll" || n == "vulkan-1.dll" || n == "openvr_api.dll") { os_err(126); return 0; } os_err(0); return sysMod(n);
}
static u64 modOf(const std::u16string& w) { std::lock_guard<std::recursive_mutex> l(g_lm); std::string n = base(to8(w)); for (auto& g : g_mods) if (g.m->name == n && g.state) return g.base; for (auto& s : g_sys) if (s == n) return sysMod(n); for (const char* k : {"kernel32.dll", "ntdll.dll", "user32.dll", "kernelbase.dll"}) if (n == k) return sysMod(n); os_err(126); return 0; }
static u32 modName(u64 m, wc* o, u32 n) { std::u16string p = EXE_PATH; if (m) { std::lock_guard<std::recursive_mutex> l(g_lm); for (auto& g : g_mods) if (g.base == m) p = g.path; if (isSys(m)) p = u"C:\\Windows\\System32\\" + to16(g_sys[(m - FAKE) >> 16]); } if (n <= p.size()) { memcpy(o, p.data(), n * 2); o[n - 1] = 0; os_err(E_SMALL); return n; } memcpy(o, p.c_str(), p.size() * 2 + 2); return (u32)p.size(); }
static u64 proc(u64 m, const char* n) {
  std::lock_guard<std::recursive_mutex> l(g_lm); u64 r = 0; if ((u64)n < 65536) { rlog("GetProcAddress by number %llu", (unsigned long long)n); } else if (isSys(m)) { std::string d = g_sys[(m - FAKE) >> 16]; if (d.find("steam_api") == 0) r = steam_proc(n); else if (shims().count(n)) r = thunk_named(n); else { static std::set<std::string> seen; if (seen.insert(n).second) rlog("not offered: %s!%s", d.c_str(), n); } }
  else for (auto& g : g_mods) if (g.base == m) { auto e = g.m->exports.find(n); if (e != g.m->exports.end()) r = second_proc(n, B + e->second); } if (!r) os_err(E_NOPROC); return r;
}
static void reg_mods() {
  DEF("LoadLibraryW", [](const wc* w) { return load(w); }); DEF("LoadLibraryExW", [](const wc* w, u64, u32) { return load(w); }); DEF("LoadLibraryA", [](const char* w) { return load(to16(w)); }); DEF("LoadLibraryExA", [](const char* w, u64, u32) { return load(to16(w)); }); DEF("FreeLibrary", [](u64) -> u32 { return 1; });
  DEF("GetModuleHandleW", [](const wc* w) -> u64 { return w ? modOf(w) : EXE; }); DEF("GetModuleHandleA", [](const char* w) -> u64 { return w ? modOf(to16(w)) : EXE; });
  DEF("GetModuleHandleExW", [](u32 f, const wc* w, u64* o) -> u32 { if (f & 4) { const Module* m = mod_at((u64)w); *o = m ? B + m->rva : 0; return m != nullptr; } *o = w ? modOf(w) : EXE; return *o != 0; });
  DEF("GetProcAddress", proc); DEF("GetModuleFileNameW", modName); DEF("GetModuleFileNameA", [](u64 m, char* o, u32 n) -> u32 { wc b[600]; modName(m, b, 600); std::string s = to8(b); if (n <= s.size()) { os_err(E_SMALL); return n; } strcpy(o, s.c_str()); return (u32)s.size(); });
}
void reg_seh(); void reg_crt(); void reg_user(); void reg_audio(); void reg_d3d(); void reg_drive(); extern std::function<void(u32)> thread_hook;
bool guest_start(const std::string& dir) {
  std::string plug = dir + "/Rune Factory 3 Special_Data/Plugins/x86_64/", err; std::vector<std::string> f{dir + "/UnityPlayer.dll", dir + "/GameAssembly.dll", dir + "/baselib.dll", plug + "cri_ware_unity.dll", plug + "SanDLL.dll", plug + "Live2DCubismCore.dll", plug + "lib_burst_generated.dll"};
  u64 t0 = os_nanos(); if (!g_rec.load(f, err)) { rlog("%s", err.c_str()); return false; } extern int host_tso(); g_rec.tsoLevel = host_tso(); g_rec.fast = !getenv("NOFAST"); extern bool host_poll(); g_rec.poll = host_poll();
  extern void cheat_hooks(Recomp&); extern void cheat_module(const std::string&, u64); cheat_hooks(g_rec); for (auto& m : g_rec.mods) cheat_module(m.name, B + m.rva);
  extern bool host_cache(u64 key, u8*& code, u32* table); extern void host_cache_save(u64 key, const std::vector<u32>& code, const u32* table, size_t used); static const u64 VERSION = 5;  // raise when the translator or the thunk layout changes
  u64 key = 0xcbf29ce484222325ull ^ VERSION ^ (u64)g_rec.tsoLevel << 8; for (size_t i = 0; i + 8 <= g_rec.image.size(); i += 8) { key = (key ^ *(u64*)&g_rec.image[i]) * 0x100000001b3ull; key ^= key >> 29; }
  u8* im = (u8*)host_image(B, Recomp::SPAN); memcpy(im, g_rec.image.data(), std::min<size_t>(g_rec.image.size(), Recomp::THUNKS)); g_table = (u32*)host_table((size_t)Recomp::SPAN * 4);
  if (host_cache(key, g_code, g_table)) rlog("translated code from an earlier start, ready in %.1f s", (os_nanos() - t0) / 1e9);
  else {
    g_rec.translate(); rlog("translated %zu instructions into %zu MB in %.1f s", g_rec.st.insns, g_rec.code.size() >> 18, (os_nanos() - t0) / 1e9); size_t used = 0; for (auto& m : g_rec.mods) used = std::max<size_t>(used, m.rva + m.size);
    for (auto& m : g_rec.map) g_table[m.first] = m.second; host_cache_save(key, g_rec.code, g_table, used); if (!host_cache(key, g_code, g_table)) g_code = host_code_place(g_rec.code.data(), g_rec.code.size() * 4);
  }
  { int h = os_open((dir + "/Rune Factory 3 Special.exe").c_str(), true, false, false, false, false); if (h >= 0) { os_pread(h, (void*)EXE, 4096, 0); os_close(h); } }
  g_rec.image = {}; g_rec.code = {}; g_peb = (u8*)os_vm(nullptr, 65536, true, 4); *(u64*)(g_peb + 0x10) = EXE; *(u64*)(g_peb + 0x20) = (u64)g_peb + 0x1000;
  extern u64* (*tls_place)(); tls_place = [] { return (u64*)(gself()->teb + 0x1480); }; thunk_reserve((u32)g_rec.imports.size()); reg_sync(); reg_file(); reg_misc(); reg_user(); reg_audio(); reg_d3d(); reg_drive(); reg_seh(); reg_crt(); reg_mods();
  int miss = 0; for (size_t i = 0; i < g_rec.imports.size(); i++) {  // thunk cells are numbered like the imports, so these come first
    auto& m = g_rec.imports[i]; auto it = shims().find(m.name[0] == '#' ? m.dll + "!" + m.name : m.name); if (it == shims().end()) { std::string n = m.dll + "!" + m.name; rlog("not written: %s", n.c_str()); miss++; thunk_set((u32)i, n, [n](Ctx*) { fatal("missing function %s", n.c_str()); }); } else thunk_set((u32)i, m.name, it->second);
  }
  rlog("%zu imports, %d not written", g_rec.imports.size(), miss); g_retAddr = thunk_new("return address", [](Ctx*) { fatal("ran into a return address"); });
  for (auto& m : g_rec.mods) { bool top = m.path.find("Plugins") == m.path.npos; GMod g{&m, B + m.rva, (top ? u"G:\\game\\" : u"G:\\game\\Rune Factory 3 Special_Data\\Plugins\\x86_64\\") + to16(m.path.substr(m.path.find_last_of('/') + 1))}; if (m.tls) { g.tls = (int)g_ntls++; *(u32*)((const u64*)(B + m.tls))[2] = (u32)g.tls; } g_mods.push_back(g); }
  for (auto& g : g_mods) if (g.m->name == "gameassembly.dll") g.deps = {"baselib.dll"};
  thread_hook = [](u32 why) { std::vector<GMod*> o; { std::lock_guard<std::recursive_mutex> l(g_lm); o = g_order; } if (why == 3) std::reverse(o.begin(), o.end()); for (auto* g : o) notify(*g, why); };
  return true;
}
int guest_main() { wself()->stack = 8 << 20; gself(); u64 u = load(u"UnityPlayer.dll"); static wc none[1] = {0}; int r = (int)guest_call(proc(u, "UnityMain"), {EXE, 0, (u64)none, 1}); rlog("UnityMain returned %d", r); return r; }
