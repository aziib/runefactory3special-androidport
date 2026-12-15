// The few C library functions SanDLL and the Burst library import.
#include "win.h"
#include <cmath>
#include <cstdio>
#include <mutex>
// printf over a guest va_list (8 byte slots)
static int fmt(char* o, size_t n, const char* f, u64* va) {
  std::string s;
  for (; *f; f++) {
    if (*f != '%') { s += *f; continue; } std::string sp = "%"; f++; int ll = 0; bool h = false;
    for (;; f++) { if (*f == '*') { sp += std::to_string((int)*va++); } else if (strchr("-+ #0123456789.", *f) && *f) sp += *f; else if (*f == 'l' || *f == 'z' || *f == 'j') ll += *f == 'l' ? 1 : 2; else if (*f == 'h') h = true; else if (*f == 'I' && f[1] == '6') { f += 2; ll = 2; } else break; }
    char b[600]; b[0] = 0; char k = *f; if (!k) break;
    switch (k) {
      case '%': b[0] = '%'; b[1] = 0; break; case 'c': sp += 'c'; snprintf(b, sizeof b, sp.c_str(), (int)*va++); break;
      case 's': { const char* t = (const char*)*va++; sp += 's'; if (!t) t = "(null)"; int w = snprintf(b, sizeof b, sp.c_str(), t); if (w >= (int)sizeof b) { std::string l((size_t)w + 1, 0); snprintf(&l[0], l.size(), sp.c_str(), t); l.pop_back(); s += l; b[0] = 0; } break; }
      case 'd': case 'i': sp += "lld"; snprintf(b, sizeof b, sp.c_str(), ll > 1 ? (long long)*va : (long long)(i32)*va); va++; break; case 'u': case 'x': case 'X': case 'o': sp += "ll"; sp += k; snprintf(b, sizeof b, sp.c_str(), ll > 1 ? (unsigned long long)*va : h ? (unsigned long long)(u16)*va : (unsigned long long)(u32)*va); va++; break;
      case 'p': snprintf(b, sizeof b, "%016llX", (unsigned long long)*va++); break; case 'f': case 'F': case 'g': case 'G': case 'e': case 'E': case 'a': { double d; memcpy(&d, va++, 8); sp += k; snprintf(b, sizeof b, sp.c_str(), d); break; }
      default: rlog("printf: %%%c not handled", k);
    }
    s += b;
  }
  if (o && n) { size_t m = s.size() < n ? s.size() : n - 1; memcpy(o, s.data(), m); o[m] = 0; } return (int)s.size();
}
void reg_crt() {
  DEF("memcpy", [](void* d, const void* s, u64 n) -> void* { return memmove(d, s, n); }); DEF("memmove", [](void* d, const void* s, u64 n) -> void* { return memmove(d, s, n); }); DEF("memset", [](void* d, i32 v, u64 n) -> void* { return memset(d, v, n); });
  DEF("malloc", [](u64 n) -> void* { return w_alloc(n); }); DEF("free", [](void* p) { if (p) w_free(p); }); DEF("_callnewh", [](u64) -> i32 { return 0; });
  DEF("sqrt", [](double x) { return std::sqrt(x); }); DEF("acos", [](double x) { return std::acos(x); }); DEF("log10", [](double x) { return std::log10(x); }); DEF("ceil", [](double x) { return std::ceil(x); });
  DEF("strnlen", [](const char* s, u64 n) -> u64 { return strnlen(s, n); }); DEF("strncmp", [](const char* a, const char* b, u64 n) -> i32 { return strncmp(a, b, n); });
  DEF("strcat_s", [](char* d, u64 n, const char* s) -> i32 { size_t a = strlen(d), b = strlen(s); if (a + b >= n) { if (n) d[0] = 0; return 34; } memcpy(d + a, s, b + 1); return 0; });
  DEF("strncpy_s", [](char* d, u64 n, const char* s, u64 c) -> i32 { size_t l = strnlen(s, c); if (l >= n) { if (c == ~0ull && n) { memcpy(d, s, n - 1); d[n - 1] = 0; return 80; } if (n) d[0] = 0; return 34; } memcpy(d, s, l); d[l] = 0; return 0; });
  DEF("__stdio_common_vsprintf", [](u64, char* o, u64 n, const char* f, u64, u64* va) -> i32 { int r = fmt(o, n, f, va); return o && (u64)r >= n ? -1 : r; }); DEF("__stdio_common_vsprintf_s", [](u64, char* o, u64 n, const char* f, u64, u64* va) -> i32 { int r = fmt(o, n, f, va); if ((u64)r >= n) { if (n) o[0] = 0; return -1; } return r; });
  DEF("_initterm", [](u64* a, u64* b) { for (; a < b; a++) if (*a) guest_call(*a); }); DEF("_initterm_e", [](u64* a, u64* b) -> i32 { for (; a < b; a++) if (*a) if (i32 r = (i32)guest_call(*a)) return r; return 0; });
  for (const char* n : {"_configure_narrow_argv", "_initialize_narrow_environment", "_initialize_onexit_table", "_register_onexit_function", "_execute_onexit_table", "_crt_atexit", "_cexit", "_seh_filter_dll", "__std_type_info_destroy_list", "_Mtx_destroy_in_situ"}) DEF(n, []() -> i32 { return 0; });
  for (const char* n : {"terminate", "__std_terminate", "_invalid_parameter_noinfo_noreturn", "?_Throw_C_error@std@@YAXH@Z", "?_Xlength_error@std@@YAXPEBD@Z"}) shims()[n] = [n](Ctx*) { fatal("the game stopped itself (%s)", n); };
  DEF("__std_exception_copy", [](u64* s, u64* d) { d[0] = s[0]; d[1] = 0; if ((s[1] & 255) && s[0]) { size_t n = strlen((char*)s[0]) + 1; void* p = w_alloc(n); memcpy(p, (void*)s[0], n); d[0] = (u64)p; d[1] = 1; } }); DEF("__std_exception_destroy", [](u64* d) { if (d[1] & 255) w_free((void*)d[0]); d[0] = d[1] = 0; });
  static thread_local u64 cur[2]; DEF("__current_exception", []() -> void* { return &cur[0]; }); DEF("__current_exception_context", []() -> void* { return &cur[1]; });
  DEF("_Mtx_init_in_situ", [](u64* m, i32) { m[0] = (u64) new std::recursive_mutex; }); DEF("_Mtx_lock", [](u64* m) -> i32 { ((std::recursive_mutex*)m[0])->lock(); return 0; }); DEF("_Mtx_unlock", [](u64* m) -> i32 { ((std::recursive_mutex*)m[0])->unlock(); return 0; });
}
