// Memory, time, text, locale, environment, registry, random numbers, and the long tail that only has to say no politely.
#include "win.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwctype>
#include <map>
#include <mutex>

// ---- text
size_t wlen(const wc* s) { size_t n = 0; while (s[n]) n++; return n; }
std::u16string to16(const std::string& s) {
  std::u16string r; for (size_t i = 0; i < s.size();) { u8 c = (u8)s[i]; u32 v; int n = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 0; bool ok = n && i + n <= s.size(); for (int k = 1; ok && k < n; k++) ok = ((u8)s[i + k] & 0xC0) == 0x80;
    if (!ok) { r += (wc)0xFFFD; i++; continue; } v = n == 1 ? c : c & (0xFF >> (n + 1)); for (int k = 1; k < n; k++) v = v << 6 | ((u8)s[i + k] & 63); i += n; if (v > 0xFFFF) { v -= 0x10000; r += (wc)(0xD800 + (v >> 10)); r += (wc)(0xDC00 + (v & 1023)); } else r += (wc)v; }
  return r;
}
std::string to8(const wc* s, int n) {
  if (!s) return ""; if (n < 0) n = (int)wlen(s); std::string r;
  for (int i = 0; i < n; i++) { u32 v = s[i]; if (v >= 0xD800 && v < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) v = 0x10000 + ((v - 0xD800) << 10) + (s[++i] - 0xDC00); else if (v >= 0xD800 && v < 0xE000) v = 0xFFFD;
    if (v < 0x80) r += (char)v; else if (v < 0x800) { r += (char)(0xC0 | v >> 6); r += (char)(0x80 | (v & 63)); } else if (v < 0x10000) { r += (char)(0xE0 | v >> 12); r += (char)(0x80 | (v >> 6 & 63)); r += (char)(0x80 | (v & 63)); } else { r += (char)(0xF0 | v >> 18); r += (char)(0x80 | (v >> 12 & 63)); r += (char)(0x80 | (v >> 6 & 63)); r += (char)(0x80 | (v & 63)); } }
  return r;
}
static bool simple(wc c) { return (c >= 0xC0 && c <= 0x24F) || (c >= 0x370 && c <= 0x52F) || (c >= 0x1E00 && c <= 0x1FFF) || (c >= 0xFF21 && c <= 0xFF5A); }
wc wupper(wc c) { if (c < 128) return c >= 'a' && c <= 'z' ? c - 32 : c; if (!simple(c)) return c; return c == 0xFF ? 0x178 : (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) || (c >= 0x430 && c <= 0x44F) || (c >= 0xFF41 && c <= 0xFF5A) ? c - 32 : c >= 0x450 && c <= 0x45F ? c - 80 : ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x1E00 && c <= 0x1E95) || (c >= 0x460 && c <= 0x481)) ? c & ~1 : c; }
wc wlower(wc c) { if (c < 128) return c >= 'A' && c <= 'Z' ? c + 32 : c; if (!simple(c)) return c; return (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F) || (c >= 0xFF21 && c <= 0xFF3A) ? c + 32 : c >= 0x400 && c <= 0x40F ? c + 80 : ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x1E00 && c <= 0x1E95) || (c >= 0x460 && c <= 0x481)) ? c | 1 : c; }
static u16 ctype1(wc c) {
  u16 r = 0; if (c >= '0' && c <= '9') r = 0x284; else if ((c >= 'A' && c <= 'Z')) r = 0x301 | (c <= 'F' ? 0x80 : 0); else if (c >= 'a' && c <= 'z') r = 0x302 | (c <= 'f' ? 0x80 : 0); else if (c == ' ') r = 0x248; else if (c == 9) r = 0x268; else if (c >= 10 && c <= 13) r = 0x228; else if (c < 32 || c == 127) r = 0x220; else if (c < 128) r = 0x210;
  else if (c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A)) r = 0x208; else if (c < 0xC0 || c == 0xD7 || c == 0xF7) r = c < 0xA0 ? 0x220 : 0x210; else if (wlower(c) != c) r = 0x301; else if (wupper(c) != c) r = 0x302; else if ((c >= 0x2010 && c < 0x2C00) || (c >= 0x3001 && c < 0x3040) || (c >= 0xFF01 && c <= 0xFF0F)) r = 0x210; else r = 0x300; return r;
}
static i32 mb2wc(u32 cp, u32 fl, const char* s, i32 n, wc* o, i32 c) {
  if (!n || !s) { os_err(E_PARAM); return 0; } std::string in(s, n < 0 ? strlen(s) + 1 : (size_t)n); std::u16string w;
  if (cp == 1252 || cp == 28591 || cp == 20127) { static const u16 hi[32] = {0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178}; for (char ch : in) { u8 b = (u8)ch; w += (wc)(b >= 0x80 && b < 0xA0 && cp == 1252 ? hi[b - 0x80] : b); } }
  else { w = to16(in); if (fl & 8 && w.find((wc)0xFFFD) != w.npos && in.find("\xEF\xBF\xBD") == in.npos) { os_err(1113); return 0; } }
  if (!c) return (i32)w.size(); if ((i32)w.size() > c) { memcpy(o, w.data(), (size_t)c * 2); os_err(E_SMALL); return 0; } memcpy(o, w.data(), w.size() * 2); return (i32)w.size();
}
static i32 wc2mb(u32 cp, u32, const wc* s, i32 n, char* o, i32 c, const char*, u32* used) {
  if (!n || !s) { os_err(E_PARAM); return 0; } if (used) *used = 0; if (n < 0) n = (i32)wlen(s) + 1; std::string r; if (cp == 1252 || cp == 28591 || cp == 20127) for (i32 i = 0; i < n; i++) r += s[i] < 256 ? (char)s[i] : '?'; else r = to8(s, n);
  if (!c) return (i32)r.size(); if ((i32)r.size() > c) { memcpy(o, r.data(), (size_t)c); os_err(E_SMALL); return 0; } memcpy(o, r.data(), r.size()); return (i32)r.size();
}
static i32 put16(const std::u16string& s, wc* o, i32 n) { if (!n) return (i32)s.size() + 1; if (n < (i32)s.size() + 1) { os_err(E_SMALL); return 0; } memcpy(o, s.c_str(), s.size() * 2 + 2); return (i32)s.size() + 1; }
static i32 lcmap(u32 f, const wc* s, i32 n, wc* o, i32 c) {
  if (n < 0) n = (i32)wlen(s) + 1; if (f & 0x400) { i32 z = n * 2 + 1; if (!c) return z; if (c < z) { os_err(E_SMALL); return 0; } u8* b = (u8*)o; for (i32 i = 0; i < n; i++) { wc u = f & 1 ? wupper(s[i]) : s[i]; b[2 * i] = (u8)(u >> 8); b[2 * i + 1] = (u8)u; } b[z - 1] = 0; return z; }
  if (!c) return n; if (c < n) { os_err(E_SMALL); return 0; } for (i32 i = 0; i < n; i++) o[i] = f & 0x200 ? wupper(s[i]) : f & 0x100 ? wlower(s[i]) : s[i]; return n;
}
static i32 cmpstr(u32 f, const wc* a, i32 n, const wc* b, i32 m) {  // 1 less, 2 equal, 3 greater. Letters first ignoring case, then lower before upper, as Windows does
  if (n < 0) n = (i32)wlen(a); if (m < 0) m = (i32)wlen(b); auto key = [](wc c) -> int { wc u = wupper(c); return (u >= 'A' && u <= 'Z') || u >= 128 ? 0x10000 + u : u >= '0' && u <= '9' ? 0x8000 + u : u; };
  i32 k = std::min(n, m); for (i32 i = 0; i < k; i++) { int x = key(a[i]), y = key(b[i]); if (x != y) return x < y ? 1 : 3; } if (n != m) return n < m ? 1 : 3;
  if (!(f & 0x11)) for (i32 i = 0; i < k; i++) if (a[i] != b[i]) return a[i] > b[i] ? 1 : 3; return 2;
}
static std::map<u32, const wc*>& locale() {
  static std::map<u32, const wc*> t{{0x01, u"0409"}, {0x02, u"English (United States)"}, {0x03, u"ENU"}, {0x04, u"English (United States)"}, {0x05, u"1"}, {0x06, u"United States"}, {0x07, u"USA"}, {0x08, u"United States"}, {0x09, u"0409"}, {0x0A, u"1"}, {0x0B, u"437"}, {0x0C, u","}, {0x0D, u"1"}, {0x0E, u"."}, {0x0F, u","}, {0x10, u"3;0"}, {0x11, u"2"}, {0x12, u"1"}, {0x13, u"0123456789"}, {0x14, u"$"}, {0x15, u"USD"}, {0x16, u"."}, {0x17, u","}, {0x18, u"3;0"}, {0x19, u"2"}, {0x1A, u"2"}, {0x1B, u"0"}, {0x1C, u"0"}, {0x1D, u"/"}, {0x1E, u":"}, {0x1F, u"M/d/yyyy"}, {0x20, u"dddd, MMMM d, yyyy"}, {0x1003, u"h:mm:ss tt"}, {0x21, u"0"}, {0x23, u"0"}, {0x25, u"0"}, {0x28, u"AM"}, {0x29, u"PM"}, {0x52, u"3"}, {0x53, u"0"}, {0x54, u"1"}, {0x55, u"0"}, {0x56, u"1"}, {0x57, u"0"}, {0x50, u""}, {0x51, u"-"}, {0x59, u"en"}, {0x5A, u"US"}, {0x5C, u"en-US"}, {0x6D, u"en"}, {0x79, u"h:mm tt"}, {0x1001, u"English"}, {0x1002, u"United States"}, {0x1004, u"1252"}, {0x1005, u"0"}, {0x1006, u"MMMM yyyy"}, {0x1007, u"US Dollar"}, {0x1008, u"US Dollar"}, {0x1009, u"1"}, {0x100C, u"6"}, {0x100D, u"0"}, {0x1010, u"1"}, {0x2A, u"Monday"}, {0x2B, u"Tuesday"}, {0x2C, u"Wednesday"}, {0x2D, u"Thursday"}, {0x2E, u"Friday"}, {0x2F, u"Saturday"}, {0x30, u"Sunday"}, {0x31, u"Mon"}, {0x32, u"Tue"}, {0x33, u"Wed"}, {0x34, u"Thu"}, {0x35, u"Fri"}, {0x36, u"Sat"}, {0x37, u"Sun"}, {0x38, u"January"}, {0x39, u"February"}, {0x3A, u"March"}, {0x3B, u"April"}, {0x3C, u"May"}, {0x3D, u"June"}, {0x3E, u"July"}, {0x3F, u"August"}, {0x40, u"September"}, {0x41, u"October"}, {0x42, u"November"}, {0x43, u"December"}, {0x44, u"Jan"}, {0x45, u"Feb"}, {0x46, u"Mar"}, {0x47, u"Apr"}, {0x48, u"May"}, {0x49, u"Jun"}, {0x4A, u"Jul"}, {0x4B, u"Aug"}, {0x4C, u"Sep"}, {0x4D, u"Oct"}, {0x4E, u"Nov"}, {0x4F, u"Dec"}};
  return t;
}
static i32 localeInfo(u32 ty, wc* o, i32 c) {
  auto it = locale().find(ty & 0xFFFF); if (it == locale().end()) { rlog("locale item %x is not known", ty); os_err(E_PARAM); return 0; }
  if (ty & 0x20000000) { u32 v = (u32)strtoul(to8(it->second).c_str(), nullptr, (ty & 0xFFFF) == 1 || (ty & 0xFFFF) == 9 ? 16 : 10); if (c) memcpy(o, &v, 4); return 2; } return put16(it->second, o, c);
}

// ---- memory
static const u64 HM = 0x3350414548464Eull;  // marks our heap blocks
struct Hd { u64 n, magic; };
static void* halloc(u32 f, u64 n) { Hd* h = (Hd*)(f & 8 ? calloc(1, n + 16) : malloc(n + 16)); if (!h) { os_err(E_MEMORY); return nullptr; } h->n = n; h->magic = HM; return h + 1; }
static bool mine(void* p) { return p && ((u64)p & 15) == 0 && ((Hd*)p)[-1].magic == HM; }
static u32 hfree(void* p) { if (!p) return 1; if (!mine(p)) { rlog("free of unknown block %p from %llx", p, (unsigned long long)rt_caller()); return 0; } Hd* h = (Hd*)p - 1; h->magic = 0; free(h); return 1; }
static void* hre(u32 f, void* p, u64 n) { if (!mine(p)) { rlog("realloc of unknown block %p", p); return nullptr; } Hd* h = (Hd*)p - 1; u64 old = h->n; if (f & 16) return n <= old ? p : nullptr; h = (Hd*)realloc(h, n + 16); if (!h) { os_err(E_MEMORY); return nullptr; } h->n = n; if (f & 8 && n > old) memset((u8*)(h + 1) + old, 0, n - old); return h + 1; }
void* w_alloc(size_t n) { return halloc(0, n); } void w_free(void* p) { hfree(p); }
std::recursive_mutex g_vmm;
struct Region { u64 n; u32 prot; std::vector<u32> page; };  // page: protection per 4 KB page, 0 = only reserved
static std::map<u64, Region> g_vm;
static Region* find(u64 a, u64& base) { auto it = g_vm.upper_bound(a); if (it == g_vm.begin()) return nullptr; --it; if (a >= it->first + it->second.n) return nullptr; base = it->first; return &it->second; }
static u64 valloc(u64 a, u64 n, u32 ty, u32 prot) {
  std::lock_guard<std::recursive_mutex> l(g_vmm); if (!n) { os_err(E_PARAM); return 0; } u64 b;
  if (ty & 0x80000) return a;  // MEM_RESET
  if (ty & 0x2000 || !a) { u64 lo = a & ~0xFFFFull; n = (a - lo + n + 4095) & ~4095ull; void* p = os_vm((void*)lo, n, ty & 0x1000, prot & 0xFF); if (!p) { os_err(a ? 487 : E_MEMORY); return 0; } Region& r = g_vm[(u64)p]; r.n = n; r.prot = prot; r.page.assign(n / 4096, ty & 0x1000 ? prot : 0); return (u64)p; }
  u64 lo = a & ~4095ull; n = (a + n - lo + 4095) & ~4095ull; Region* r = find(lo, b); if (!r || lo + n > b + r->n) { os_err(487); return 0; }
  if (!os_vm_commit((void*)lo, n, prot & 0xFF)) { os_err(E_MEMORY); return 0; } for (u64 i = (lo - b) / 4096; i < (lo - b + n) / 4096; i++) r->page[i] = prot; return lo;
}
static u32 vfree(u64 a, u64 n, u32 ty) {
  std::lock_guard<std::recursive_mutex> l(g_vmm); u64 b; Region* r = find(a, b); if (!r) { os_err(487); return 0; } if (ty & 0x8000) { if (a != b) { os_err(487); return 0; } os_vm_free((void*)b, r->n); g_vm.erase(b); return 1; }
  u64 lo = n ? a & ~4095ull : b, hi = n ? std::min<u64>(b + r->n, (a + n + 4095) & ~4095ull) : b + r->n; for (u64 i = (lo - b) / 4096; i < (hi - b) / 4096; i++) r->page[i] = 0; return os_vm_decommit((void*)lo, hi - lo);
}
static u64 vquery(u64 a, u64* o, u64 z) {
  if (z < 48) return 0; std::lock_guard<std::recursive_mutex> l(g_vmm); a &= ~4095ull; u64 b; Region* r = find(a, b); extern bool host_query(u64 a, u64* o); if (!r) return host_query(a, o) ? 48 : 0;
  size_t i = (a - b) / 4096, j = i; u32 p = r->page[i]; while (j < r->page.size() && r->page[j] == p) j++; u32* w = (u32*)o; o[0] = a; o[1] = b; w[4] = r->prot; w[5] = 0; o[3] = (j - i) * 4096; w[8] = p ? 0x1000 : 0x2000; w[9] = p; w[10] = 0x20000; w[11] = 0; return 48;
}

// ---- time. FILETIME is UTC in 100 ns units since 1601
struct Sys { u16 y, mo, wd, d, h, mi, s, ms; };
static void ft2sys(u64 t, Sys* s) {
  u64 ms = t / 10000; s->ms = (u16)(ms % 1000); u64 sec = ms / 1000; s->s = (u16)(sec % 60); s->mi = (u16)(sec / 60 % 60); s->h = (u16)(sec / 3600 % 24); i64 d = (i64)(sec / 86400); s->wd = (u16)((d + 1) % 7);
  i64 z = d + 584694 - 0; i64 era = (z = d - 134774 + 719468) / 146097; i64 doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153; s->d = (u16)(doy - (153 * mp + 2) / 5 + 1); s->mo = (u16)(mp < 10 ? mp + 3 : mp - 9); s->y = (u16)(yoe + era * 400 + (s->mo <= 2));
}
static u64 sys2ft(const Sys* s) { i64 y = s->y - (s->mo <= 2), era = y / 400, yoe = y - era * 400, doy = (153 * (s->mo + (s->mo > 2 ? -3 : 9)) + 2) / 5 + s->d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy, d = era * 146097 + doe - 719468 + 134774; return (u64)(((d * 24 + s->h) * 60 + s->mi) * 60 + s->s) * 10000000 + s->ms * 10000ull; }
static void tzInfo(u8* p, bool dyn) { memset(p, 0, dyn ? 432 : 172); i32 b = os_bias(); memcpy(p, &b, 4); const wc n[] = u"Local Time"; memcpy(p + 4, n, sizeof n); memcpy(p + 88, n, sizeof n); if (dyn) { memcpy(p + 172, n, sizeof n); p[428] = 1; } }
static std::u16string fmtTime(const Sys& s, const std::u16string& f) {
  std::u16string r; for (size_t i = 0; i < f.size();) { wc c = f[i]; size_t n = 1; while (i + n < f.size() && f[i + n] == c) n++; char b[16]; auto num = [&](int v, int w) { snprintf(b, sizeof b, w > 1 ? "%02d" : "%d", v); r += to16(b); }; i += n; int w = (int)std::min<size_t>(n, 2);
    switch (c) { case 'd': if (n >= 3) { const wc* x = locale()[(n == 3 ? 0x31 : 0x2A) + (s.wd + 6) % 7]; r += x; } else num(s.d, w); break; case 'M': if (n >= 3) r += locale()[(n == 3 ? 0x44 : 0x38) + s.mo - 1]; else num(s.mo, w); break; case 'y': if (n > 2) r += to16(std::to_string(s.y)); else num(s.y % 100, 2); break; case 'h': num(s.h % 12 ? s.h % 12 : 12, w); break; case 'H': num(s.h, w); break; case 'm': num(s.mi, w); break; case 's': num(s.s, w); break; case 't': r += std::u16string(s.h < 12 ? u"AM" : u"PM").substr(0, n); break; case '\'': while (i < f.size() && f[i] != '\'') r += f[i++]; i++; break; default: r.append(n, c); } }
  return r;
}

// ---- environment and registry
static std::mutex g_em; static std::map<std::u16string, std::u16string> g_env{{u"PATH", u"G:\\game"}, {u"TEMP", u"S:\\temp"}, {u"TMP", u"S:\\temp"}, {u"USERNAME", u"Player"}, {u"COMPUTERNAME", u"ANDROID"}, {u"SystemRoot", u"C:\\Windows"}, {u"OS", u"Windows_NT"}, {u"NUMBER_OF_PROCESSORS", u"8"}};
static std::u16string up(std::u16string s) { for (auto& c : s) c = wupper(c); return s; }
static std::u16string* env(const std::u16string& n) { std::u16string k = up(n); for (auto& e : g_env) if (up(e.first) == k) return &e.second; return nullptr; }
static void setEnv(const std::u16string& n, const std::u16string* v) { std::lock_guard<std::mutex> l(g_em); for (auto it = g_env.begin(); it != g_env.end(); ++it) if (up(it->first) == up(n)) { g_env.erase(it); break; } if (v) g_env[n] = *v; }
struct RVal { std::u16string name; u32 type; std::vector<u8> d; }; static std::mutex g_rm; static std::map<std::u16string, std::vector<RVal>> g_reg; static bool g_rload;
static void regLoad() { if (g_rload) return; g_rload = true; FILE* f = fopen((cfg.saveDir + "/registry.bin").c_str(), "rb"); if (!f) return; u32 h[4]; while (fread(h, 4, 4, f) == 4 && h[0] < 4096 && h[1] < 4096 && h[3] < 1 << 24) { std::u16string k(h[0], 0), n(h[1], 0); std::vector<u8> d(h[3]); if (fread(&k[0], 2, h[0], f) != h[0] || (h[1] && fread(&n[0], 2, h[1], f) != h[1]) || (h[3] && fread(d.data(), 1, h[3], f) != h[3])) break; g_reg[k].push_back({n, h[2], d}); } fclose(f); }
static void regSave() { std::string p = cfg.saveDir + "/registry.bin"; FILE* f = fopen((p + ".new").c_str(), "wb"); if (!f) return; for (auto& k : g_reg) for (auto& v : k.second) { u32 h[4] = {(u32)k.first.size(), (u32)v.name.size(), v.type, (u32)v.d.size()}; fwrite(h, 4, 4, f); fwrite(k.first.data(), 2, h[0], f); fwrite(v.name.data(), 2, h[1], f); fwrite(v.d.data(), 1, h[3], f); } fclose(f); os_rename((p + ".new").c_str(), p.c_str()); }
static std::u16string regKey(u64 h, const wc* s) { std::u16string r; if ((h & 0xFFFFFFF0) == 0x80000000) r = h & 15 ? (h & 15) == 1 ? u"HKCU" : u"HKLM" : u"HKCR"; else { Held o(h, O_OTHER); if (!o) return u""; r = o->name.substr(1); } if (s && *s) r += u"\\" + std::u16string(s); return up(r); }
static i32 regOpen(u64 h, const wc* s, u64* out, bool create) { std::lock_guard<std::mutex> l(g_rm); regLoad(); std::u16string k = regKey(h, s); if (k.empty()) return E_BADH; if (!g_reg.count(k)) { if (!create) return E_FILE; g_reg[k]; } Obj* o = obj_new(O_OTHER); o->name = u"*" + k; *out = h_new(o); return 0; }
static i32 regGet(u64 h, const std::u16string& n, u32* t, u8* d, u32* c, bool ansi) {
  std::lock_guard<std::mutex> l(g_rm); regLoad(); auto it = g_reg.find(regKey(h, nullptr)); if (it == g_reg.end()) return E_FILE; for (auto& v : it->second) if (up(v.name) == up(n)) { std::vector<u8> x = v.d; if (ansi && (v.type == 1 || v.type == 2)) { std::string s = to8((const wc*)x.data(), (int)x.size() / 2); x.assign(s.begin(), s.end()); } if (t) *t = v.type; u32 have = c ? *c : 0; if (c) *c = (u32)x.size(); if (d) { if (have < x.size()) return E_MORE; memcpy(d, x.data(), x.size()); } return 0; } return E_FILE;
}
static i32 regSet(u64 h, const std::u16string& n, u32 t, const u8* d, u32 c, bool ansi) { std::lock_guard<std::mutex> l(g_rm); regLoad(); std::vector<u8> x(d, d + c); if (ansi && (t == 1 || t == 2)) { std::u16string w = to16(std::string((const char*)d, c)); x.assign((u8*)w.data(), (u8*)(w.data() + w.size())); } auto& k = g_reg[regKey(h, nullptr)]; bool f = false; for (auto& v : k) if (up(v.name) == up(n)) { f = true; if (v.type == t && v.d == x) return 0; v.type = t; v.d = x; } if (!f) k.push_back({n, t, x}); regSave(); return 0; }
static i32 folderOut(const wc* p, wc* o) { std::u16string q; for (const wc* c = p;; c++) { if ((*c == '\\' || !*c) && q.size() > 2) { std::string h = host_path(q); if (!h.empty()) os_mkdir(h.c_str()); } if (!*c) break; q += *c; } memcpy(o, p, wlen(p) * 2 + 2); return 0; }
void (*atExit)();
#define NO(name, ...) DEF(name, [](__VA_ARGS__) -> u32 { os_err(E_NOTSUP); return 0; })

void reg_misc() {
  DEF("GetLastError", []() { return os_geterr(); }); DEF("SetLastError", [](u32 e) { os_err(e); });
  DEF("GetProcessHeap", []() -> u64 { return 0x50000; }); DEF("HeapAlloc", [](u64, u32 f, u64 n) { return halloc(f, n); }); DEF("HeapFree", [](u64, u32, void* p) { return hfree(p); }); DEF("HeapReAlloc", [](u64, u32 f, void* p, u64 n) { return hre(f, p, n); }); DEF("HeapSize", [](u64, u32, void* p) -> u64 { return mine(p) ? ((Hd*)p)[-1].n : ~0ull; });
  DEF("HeapQueryInformation", [](u64, u32, u32* d, u64 n, u64* r) -> u32 { if (n >= 4) *d = 2; if (r) *r = 4; return 1; }); DEF("HeapValidate", [](u64, u32, void*) -> u32 { return 1; });
  DEF("LocalAlloc", [](u32 f, u64 n) { return halloc(f & 0x40 ? 8 : 0, n); }); DEF("LocalFree", [](void* p) -> u64 { hfree(p); return 0; }); DEF("GlobalAlloc", [](u32 f, u64 n) { return halloc(f & 0x40 ? 8 : 0, n); }); DEF("GlobalFree", [](void* p) -> u64 { hfree(p); return 0; }); DEF("GlobalLock", [](u64 p) { return p; }); DEF("GlobalUnlock", [](u64) -> u32 { return 1; });
  DEF("VirtualAlloc", valloc); DEF("VirtualFree", vfree); DEF("VirtualQuery", vquery);
  DEF("VirtualProtect", [](u64 a, u64 n, u32 p, u32* old) -> u32 { std::lock_guard<std::recursive_mutex> l(g_vmm); u64 b; Region* r = find(a, b); if (r) { u64 lo = a & ~4095ull, hi = std::min<u64>((a + n + 4095) & ~4095ull, b + r->n); if (old) *old = r->page[(lo - b) / 4096]; for (u64 i = (lo - b) / 4096; i < (hi - b) / 4096; i++) r->page[i] = p; return os_vm_protect((void*)lo, hi - lo, p & 0xFF); } if (old) *old = 4; return 1; });
  DEF("GlobalMemoryStatusEx", [](u64* m) -> u32 { u64 av, t = os_memory(av); ((u32*)m)[1] = (u32)(100 - av * 100 / t); m[1] = t; m[2] = av; m[3] = t * 2; m[4] = av + t; m[5] = 0x7FFFFFFE0000; m[6] = 0x7FF000000000; m[7] = 0; return 1; }); DEF("GlobalMemoryStatus", [](u64* m) { u64 av, t = os_memory(av); ((u32*)m)[1] = (u32)(100 - av * 100 / t); m[1] = t; m[2] = av; m[3] = t * 2; m[4] = av + t; m[5] = 0x7FFFFFFE0000; m[6] = 0x7FF000000000; });
  DEF("K32GetProcessMemoryInfo", [](u64, u32* p, u32 n) -> u32 { u32 cb = p[0]; memset(p, 0, n); p[0] = cb; u64* q = (u64*)p; if (n >= 72) q[1] = q[2] = q[7] = q[8] = 512ull << 20; return 1; });
  DEF("EncodePointer", [](u64 p) { return p ^ 0x5bd1e995a5a5ull; }); DEF("DecodePointer", [](u64 p) { return p ^ 0x5bd1e995a5a5ull; });

  DEF("QueryPerformanceCounter", [](u64* p) -> u32 { *p = os_nanos() / 100; return 1; }); DEF("QueryPerformanceFrequency", [](u64* p) -> u32 { *p = 10000000; return 1; });
  DEF("GetTickCount", []() -> u32 { return (u32)(os_nanos() / 1000000); }); DEF("GetTickCount64", []() -> u64 { return os_nanos() / 1000000; }); DEF("timeGetTime", []() -> u32 { return (u32)(os_nanos() / 1000000); }); DEF("timeBeginPeriod", [](u32) -> u32 { return 0; }); DEF("timeEndPeriod", [](u32) -> u32 { return 0; });
  DEF("GetSystemTimeAsFileTime", [](u64* t) { *t = os_filetime(); }); DEF("GetSystemTimePreciseAsFileTime", [](u64* t) { *t = os_filetime(); }); DEF("GetSystemTime", [](Sys* s) { ft2sys(os_filetime(), s); }); DEF("GetLocalTime", [](Sys* s) { ft2sys(os_filetime() - (i64)os_bias() * 600000000ll, s); });
  DEF("GetSystemTimes", [](u64* i, u64* k, u64* u) -> u32 { u64 t = os_nanos() / 100; if (i) *i = t / 2; if (k) *k = t / 2; if (u) *u = t / 2; return 1; });
  DEF("FileTimeToSystemTime", [](u64* t, Sys* s) -> u32 { ft2sys(*t, s); return 1; }); DEF("SystemTimeToFileTime", [](Sys* s, u64* t) -> u32 { *t = sys2ft(s); return 1; }); DEF("SystemTimeToTzSpecificLocalTime", [](u64, Sys* a, Sys* b) -> u32 { ft2sys(sys2ft(a) - (i64)os_bias() * 600000000ll, b); return 1; });
  DEF("GetTimeZoneInformation", [](u8* p) -> u32 { tzInfo(p, false); return 0; }); DEF("GetDynamicTimeZoneInformation", [](u8* p) -> u32 { tzInfo(p, true); return 0; }); DEF("GetDynamicTimeZoneInformationEffectiveYears", [](u64, u32*, u32*) -> u32 { return E_FILE; });

  DEF("MultiByteToWideChar", mb2wc); DEF("WideCharToMultiByte", wc2mb); DEF("lstrlenW", [](const wc* s) -> i32 { return s ? (i32)wlen(s) : 0; }); DEF("lstrcpyW", [](wc* d, const wc* s) { memcpy(d, s, wlen(s) * 2 + 2); return d; });
  DEF("GetACP", []() -> u32 { return 65001; }); DEF("GetOEMCP", []() -> u32 { return 65001; }); DEF("IsValidCodePage", [](u32 c) -> u32 { return c == 65001 || c == 1252 || c == 20127 || c == 28591; });
  DEF("GetCPInfo", [](u32 c, u8* o) -> u32 { if (c == 1200 || c == 1201) { os_err(E_PARAM); return 0; } memset(o, 0, 20); o[0] = c == 65001 || c < 4 ? 4 : 1; o[4] = '?'; return 1; });
  DEF("GetStringTypeW", [](u32 t, const wc* s, i32 n, u16* o) -> u32 { if (n < 0) n = (i32)wlen(s) + 1; for (i32 i = 0; i < n; i++) o[i] = t == 1 ? ctype1(s[i]) : 0; return 1; });
  DEF("LCMapStringEx", [](const wc*, u32 f, const wc* s, i32 n, wc* o, i32 c, u64, u64, u64) { return lcmap(f, s, n, o, c); }); DEF("LCMapStringW", [](u32, u32 f, const wc* s, i32 n, wc* o, i32 c) { return lcmap(f, s, n, o, c); });
  DEF("CompareStringW", [](u32, u32 f, const wc* a, i32 n, const wc* b, i32 m) { return cmpstr(f, a, n, b, m); }); DEF("CompareStringEx", [](const wc*, u32 f, const wc* a, i32 n, const wc* b, i32 m, u64, u64, u64) { return cmpstr(f, a, n, b, m); });
  DEF("GetLocaleInfoW", [](u32, u32 t, wc* o, i32 c) { return localeInfo(t, o, c); }); DEF("GetLocaleInfoEx", [](const wc*, u32 t, wc* o, i32 c) { return localeInfo(t, o, c); }); DEF("GetUserDefaultLCID", []() -> u32 { return 0x409; }); DEF("GetThreadLocale", []() -> u32 { return 0x409; }); DEF("GetUserDefaultLangID", []() -> u32 { return 0x409; }); DEF("GetUserDefaultUILanguage", []() -> u32 { return 0x409; });
  DEF("GetUserDefaultLocaleName", [](wc* o, i32 c) { return put16(u"en-US", o, c); }); DEF("LCIDToLocaleName", [](u32, wc* o, i32 c, u32) { return put16(u"en-US", o, c); }); DEF("LocaleNameToLCID", [](const wc*, u32) -> u32 { return 0x409; }); DEF("IsValidLocale", [](u32, u32) -> u32 { return 1; }); DEF("IsValidLocaleName", [](const wc*) -> u32 { return 1; });
  DEF("EnumSystemLocalesW", [](u64 f, u32) -> u32 { static const wc n[] = u"00000409"; guest_call(f, {(u64)n}); return 1; }); DEF("EnumSystemLocalesEx", [](u64 f, u32, u64 p, u64) -> u32 { static const wc n[] = u"en-US"; guest_call(f, {(u64)n, 0, p}); return 1; });
  static auto when = [](const Sys* s) { Sys t; if (s) t = *s; else ft2sys(os_filetime() - (i64)os_bias() * 600000000ll, &t); return t; };
  DEF("GetDateFormatW", [](u32, u32, const Sys* s, const wc* f, wc* o, i32 c) { return put16(fmtTime(when(s), f ? f : u"M/d/yyyy"), o, c); }); DEF("GetDateFormatEx", [](const wc*, u32, const Sys* s, const wc* f, wc* o, i32 c, const wc*) { return put16(fmtTime(when(s), f ? f : u"M/d/yyyy"), o, c); }); DEF("GetTimeFormatW", [](u32, u32, const Sys* s, const wc* f, wc* o, i32 c) { return put16(fmtTime(when(s), f ? f : u"h:mm:ss tt"), o, c); }); DEF("GetTimeFormatEx", [](const wc*, u32, const Sys* s, const wc* f, wc* o, i32 c) { return put16(fmtTime(when(s), f ? f : u"h:mm:ss tt"), o, c); });

  static std::u16string cmd = u"\"" + std::u16string(EXE_PATH) + u"\" -screen-fullscreen 0 -screen-width 1920 -screen-height 1080"; static std::string cmdA = to8(cmd);
  DEF("GetCommandLineW", []() -> const wc* { return cmd.c_str(); }); DEF("GetCommandLineA", []() -> const char* { return cmdA.c_str(); });
  DEF("CommandLineToArgvW", [](const wc*, i32* n) -> void* { size_t z = wlen(EXE_PATH) * 2 + 2; u8* p = (u8*)halloc(8, 16 + z); *(u64*)p = (u64)(p + 16); memcpy(p + 16, EXE_PATH, z); *n = 1; return p; });
  DEF("GetStartupInfoW", [](u8* p) { memset(p, 0, 104); p[0] = 104; }); DEF("GetStartupInfoA", [](u8* p) { memset(p, 0, 104); p[0] = 104; });
  DEF("GetEnvironmentVariableW", [](const wc* n, wc* o, u32 c) -> u32 { std::lock_guard<std::mutex> l(g_em); auto* v = env(n); if (!v) { os_err(203); return 0; } if (c <= v->size()) return (u32)v->size() + 1; memcpy(o, v->c_str(), v->size() * 2 + 2); return (u32)v->size(); });
  DEF("GetEnvironmentVariableA", [](const char* n, char* o, u32 c) -> u32 { std::lock_guard<std::mutex> l(g_em); auto* v = env(to16(n)); if (!v) { os_err(203); return 0; } std::string s = to8(*v); if (c <= s.size()) return (u32)s.size() + 1; strcpy(o, s.c_str()); return (u32)s.size(); });
  DEF("SetEnvironmentVariableW", [](const wc* n, const wc* v) -> u32 { std::u16string s = v ? v : u""; setEnv(n, v ? &s : nullptr); return 1; }); DEF("SetEnvironmentVariableA", [](const char* n, const char* v) -> u32 { std::u16string s = v ? to16(v) : u""; setEnv(to16(n), v ? &s : nullptr); return 1; });
  DEF("GetEnvironmentStringsW", []() -> void* { std::lock_guard<std::mutex> l(g_em); std::u16string s; for (auto& e : g_env) { s += e.first + u"=" + e.second; s += (wc)0; } s += (wc)0; void* p = halloc(0, s.size() * 2 + 2); memcpy(p, s.data(), s.size() * 2); return p; }); DEF("FreeEnvironmentStringsW", [](void* p) { return hfree(p); });
  DEF("ExpandEnvironmentStringsW", [](const wc* s, wc* o, u32 c) -> u32 { std::u16string in = s, r; for (size_t i = 0; i < in.size(); i++) { if (in[i] == '%') { size_t j = in.find(u'%', i + 1); if (j != in.npos) { std::lock_guard<std::mutex> l(g_em); if (auto* v = env(in.substr(i + 1, j - i - 1))) { r += *v; i = j; continue; } } } r += in[i]; } if (c > r.size()) memcpy(o, r.c_str(), r.size() * 2 + 2); return (u32)r.size() + 1; });

  DEF("GetCurrentProcessId", []() -> u32 { return 4242; }); DEF("GetProcessId", [](u64) -> u32 { return 4242; }); DEF("ExitProcess", [](u32 c) { rlog("the game ends: %u", c); if (atExit) atExit(); os_exit((int)c); }); DEF("TerminateProcess", [](u64, u32 c) -> u32 { rlog("the game ends itself: %x", c); if (atExit) atExit(); os_exit((int)c); return 1; }); DEF("GetExitCodeProcess", [](u64, u32* c) -> u32 { *c = 259; return 1; });
  DEF("IsDebuggerPresent", []() -> u32 { return 0; }); DEF("DebugBreak", []() { fatal("DebugBreak"); }); DEF("OutputDebugStringA", [](const char* s) { rlog("debug: %s", s); }); DEF("OutputDebugStringW", [](const wc* s) { rlog("debug: %s", to8(s).c_str()); });
  DEF("IsProcessorFeaturePresent", [](u32 f) -> u32 { return f == 6 || f == 10 || f == 13 || f == 3 || f == 8 || f == 12 || f == 2 || f == 14; });
  static auto sysinfo = [](u32* s) { memset(s, 0, 48); s[0] = 9; s[1] = 4096; ((u64*)s)[1] = 0x10000; ((u64*)s)[2] = 0x7FFFFFFEFFFF; ((u64*)s)[3] = (1ull << os_cpus()) - 1; s[8] = (u32)os_cpus(); s[9] = 8664; s[10] = 0x10000; s[11] = 0x00010006; };
  DEF("GetSystemInfo", [](u32* s) { sysinfo(s); }); DEF("GetNativeSystemInfo", [](u32* s) { sysinfo(s); }); DEF("GetProcessAffinityMask", [](u64, u64* a, u64* b) -> u32 { *a = *b = (1ull << os_cpus()) - 1; return 1; }); DEF("GetNumaHighestNodeNumber", [](u32* n) -> u32 { *n = 0; return 1; });
  DEF("GetLogicalProcessorInformation", [](u8* b, u32* n) -> u32 { u32 c = (u32)os_cpus(), z = c * 32; if (*n < z) { *n = z; os_err(E_SMALL); return 0; } memset(b, 0, z); for (u32 i = 0; i < c; i++) { *(u64*)(b + 32 * i) = 1ull << i; b[32 * i + 16] = 1; } *n = z; return 1; });
  DEF("GetLogicalProcessorInformationEx", [](u32 rel, u8* b, u32* n) -> u32 { u32 c = (u32)os_cpus(); if (rel != 0 && rel != 0xffff) { os_err(E_PARAM); return 0; } u32 z = c * 48; if (*n < z) { *n = z; os_err(E_SMALL); return 0; } memset(b, 0, z); for (u32 i = 0; i < c; i++) { u8* p = b + 48 * i; p[4] = 48; *(u16*)(p + 30) = 1; *(u64*)(p + 32) = 1ull << i; } *n = z; return 1; });
  DEF("GetVersionExW", [](u32* v) -> u32 { v[1] = 10; v[2] = 0; v[3] = 19045; v[4] = 2; *(u16*)(v + 5) = 0; if (v[0] >= 284) memset((u8*)v + 276, 0, 8), ((u8*)v)[282] = 1; return 1; }); DEF("RtlGetVersion", [](u32* v) -> u32 { v[1] = 10; v[2] = 0; v[3] = 19045; v[4] = 2; *(u16*)(v + 5) = 0; return 0; }); DEF("VerSetConditionMask", [](u64 m, u32, u32) { return m; });
  static auto ver = [](u32* v, u32 m) { u32 r[3] = {10, 0, 19045}; if (m & 2 && v[1] != r[0]) return v[1] < r[0]; if (m & 1 && v[2] != r[1]) return v[2] < r[1]; return !(m & 4) || v[3] <= r[2]; }; DEF("VerifyVersionInfoW", [](u32* v, u32 m, u64) -> u32 { if (ver(v, m)) return 1; os_err(1150); return 0; }); DEF("RtlVerifyVersionInfo", [](u32* v, u32 m, u64) -> u32 { return ver(v, m) ? 0 : 0xC0000059; });
  DEF("GetComputerNameW", [](wc* o, u32* n) -> u32 { if (*n < 8) { *n = 8; os_err(111); return 0; } memcpy(o, u"ANDROID", 16); *n = 7; return 1; }); DEF("GetUserNameW", [](wc* o, u32* n) -> u32 { if (*n < 7) { *n = 7; os_err(E_SMALL); return 0; } memcpy(o, u"Player", 14); *n = 7; return 1; }); DEF("GetUserNameA", [](char* o, u32* n) -> u32 { if (*n < 7) { *n = 7; os_err(E_SMALL); return 0; } strcpy(o, "Player"); *n = 7; return 1; });
  DEF("GetSystemDirectoryW", [](wc* o, u32 n) -> u32 { return (u32)std::max(0, put16(u"C:\\Windows\\System32", o, (i32)n) - 1); }); DEF("GetSystemDirectoryA", [](char* o, u32 n) -> u32 { if (n > 19) strcpy(o, "C:\\Windows\\System32"); return 19; }); DEF("GetWindowsDirectoryW", [](wc* o, u32 n) -> u32 { return (u32)std::max(0, put16(u"C:\\Windows", o, (i32)n) - 1); });
  DEF("GetSystemPowerStatus", [](u8* p) -> u32 { memset(p, 0, 12); p[0] = 1; p[1] = 128; p[2] = 255; memset(p + 4, 255, 8); return 1; }); DEF("SetErrorMode", [](u32) -> u32 { return 0; }); DEF("GetErrorMode", []() -> u32 { return 0; }); DEF("SetDllDirectoryW", [](const wc*) -> u32 { return 1; }); DEF("AddDllDirectory", [](const wc*) -> u64 { return 1; }); DEF("DisableThreadLibraryCalls", [](u64) -> u32 { return 1; });
  static auto msg = [](u32 e) { return "Windows error " + std::to_string(e) + "."; };
  DEF("FormatMessageW", [](u32 f, u64, u32 e, u32, u64 o, u32 n, u64) -> u32 { std::u16string s = to16(msg(e)); if (f & 0x100) { void* p = halloc(0, s.size() * 2 + 2); memcpy(p, s.c_str(), s.size() * 2 + 2); *(void**)o = p; return (u32)s.size(); } if (n <= s.size()) { os_err(E_SMALL); return 0; } memcpy((void*)o, s.c_str(), s.size() * 2 + 2); return (u32)s.size(); });
  DEF("FormatMessageA", [](u32 f, u64, u32 e, u32, u64 o, u32 n, u64) -> u32 { std::string s = msg(e); if (f & 0x100) { void* p = halloc(0, s.size() + 1); memcpy(p, s.c_str(), s.size() + 1); *(void**)o = p; return (u32)s.size(); } if (n <= s.size()) { os_err(E_SMALL); return 0; } memcpy((void*)o, s.c_str(), s.size() + 1); return (u32)s.size(); });
  static auto std_ = [](u32 w) { static u64 h[3] = {h_new(obj_new(O_OTHER)), h_new(obj_new(O_OTHER)), h_new(obj_new(O_OTHER))}; u32 i = ~w - 9; return i < 3 ? h[i] : BADH; }; DEF("GetStdHandle", [](u32 w) { return std_(w); }); DEF("SetStdHandle", [](u32, u64) -> u32 { return 1; });
  NO("AttachConsole", u32); NO("FreeConsole"); NO("GetConsoleMode", u64, u64); NO("SetConsoleMode", u64, u32); NO("FlushConsoleInputBuffer", u64); NO("ReadConsoleW", u64, u64, u32, u64, u64); NO("ReadConsoleInputW", u64, u64, u32, u64); NO("WriteConsoleW", u64, u64, u32, u64, u64); DEF("SetConsoleCtrlHandler", [](u64, u32) -> u32 { return 1; }); DEF("GetConsoleCP", []() -> u32 { return 65001; }); DEF("GetConsoleOutputCP", []() -> u32 { return 65001; });
  NO("CreateProcessW", u64, u64); NO("InitializeProcThreadAttributeList", u64, u32, u32, u64); NO("UpdateProcThreadAttribute", u64); DEF("DeleteProcThreadAttributeList", [](u64) {}); NO("OpenProcess", u32, u32, u32); NO("ReadProcessMemory", u64); NO("ShellExecuteW", u64);

  static auto rnd = [](u8* p, u32 n) { os_random(p, n); return 1u; }; DEF("CryptAcquireContextW", [](u64* p, u64, u64, u32, u32) -> u32 { *p = 0x51; return 1; }); DEF("CryptAcquireContextA", [](u64* p, u64, u64, u32, u32) -> u32 { *p = 0x51; return 1; }); DEF("CryptReleaseContext", [](u64, u32) -> u32 { return 1; }); DEF("CryptGenRandom", [](u64, u32 n, u8* p) { return rnd(p, n); }); DEF("BCryptGenRandom", [](u64, u8* p, u32 n, u32) -> i32 { rnd(p, n); return 0; }); DEF("SystemFunction036", [](u8* p, u32 n) { return rnd(p, n); });
  NO("CryptCreateHash", u64); NO("CryptDestroyHash", u64); NO("CryptGetHashParam", u64); NO("CryptHashData", u64); NO("OpenProcessToken", u64); NO("GetTokenInformation", u64); NO("GetSidSubAuthority", u64); DEF("RegisterEventSourceW", [](u64, u64) -> u64 { return 0; }); NO("DeregisterEventSource", u64); NO("ReportEventW", u64);

  DEF("RegOpenKeyExW", [](u64 h, const wc* s, u32, u32, u64* o) { return regOpen(h, s, o, false); }); DEF("RegCreateKeyW", [](u64 h, const wc* s, u64* o) { return regOpen(h, s, o, true); }); DEF("RegCreateKeyExW", [](u64 h, const wc* s, u32, u64, u32, u32, u64, u64* o, u32* d) { if (d) *d = 1; return regOpen(h, s, o, true); }); DEF("RegCloseKey", [](u64 h) -> i32 { h_close(h); return 0; });
  DEF("RegQueryValueExW", [](u64 h, const wc* n, u64, u32* t, u8* d, u32* c) { return regGet(h, n ? n : u"", t, d, c, false); }); DEF("RegQueryValueExA", [](u64 h, const char* n, u64, u32* t, u8* d, u32* c) { return regGet(h, to16(n ? n : ""), t, d, c, true); });
  DEF("RegSetValueExW", [](u64 h, const wc* n, u32, u32 t, const u8* d, u32 c) { return regSet(h, n ? n : u"", t, d, c, false); }); DEF("RegSetValueExA", [](u64 h, const char* n, u32, u32 t, const u8* d, u32 c) { return regSet(h, to16(n ? n : ""), t, d, c, true); });
  DEF("RegDeleteValueA", [](u64 h, const char* n) -> i32 { std::lock_guard<std::mutex> l(g_rm); regLoad(); auto& k = g_reg[regKey(h, nullptr)]; std::u16string u = up(to16(n)); for (size_t i = 0; i < k.size(); i++) if (up(k[i].name) == u) { k.erase(k.begin() + (long)i); regSave(); return 0; } return E_FILE; });
  DEF("SHDeleteKeyW", [](u64 h, const wc* s) -> i32 { std::lock_guard<std::mutex> l(g_rm); regLoad(); std::u16string k = regKey(h, s); if (!g_reg.count(k)) return E_FILE; g_reg[k].clear(); regSave(); return 0; });
  // folders: 1a roaming, 1c local. The known folder ids are FOLDERID_LocalAppDataLow, RoamingAppData, LocalAppData, Documents
  DEF("SHGetFolderPathW", [](u64, i32 id, u64, u32, wc* o) -> i32 { id &= 0xff; return folderOut(id == 0x1a ? u"S:\\appdata" : id == 0x1c ? u"S:\\local" : u"S:\\docs", o); });
  DEF("SHGetKnownFolderPath", [](u32* g, u32, u64, wc** o) -> i32 { *o = (wc*)halloc(0, 600); return folderOut(g[0] == 0xA520A1A4 ? u"S:\\locallow" : g[0] == 0x3EB685DB ? u"S:\\appdata" : g[0] == 0xF1B32785 ? u"S:\\local" : u"S:\\docs", *o); });
  DEF("CoTaskMemAlloc", [](u64 n) { return halloc(0, n); }); DEF("CoTaskMemFree", [](void* p) { hfree(p); }); DEF("CoTaskMemRealloc", [](void* p, u64 n) { return p ? hre(0, p, n) : halloc(0, n); });
}
