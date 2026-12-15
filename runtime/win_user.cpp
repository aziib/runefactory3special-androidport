// One screen, one visible window that fills it, a message queue, and every device Android handles elsewhere answered with "not there".
#include <atomic>
#include "win.h"
#include <algorithm>
#include <cstdarg>
#include <deque>
#include <map>
#include <mutex>
int g_dispW = 1920, g_dispH = 1080, g_dispHz = 60;
struct Win { u64 proc = 0; std::u16string cls, title; u32 style = 0, ex = 0; i32 x = 0, y = 0, w = 0, h = 0; std::map<i32, u64> data; bool vis = false, dead = false; u32 tid = 0; };
struct Cls { u64 proc; std::u16string name; };
struct Msg { u64 h; u32 m, pad; u64 w, l; u32 t; i32 px, py, pad2; };
static_assert(sizeof(Msg) == 48, "MSG");
static std::recursive_mutex g_um; static std::vector<Win*> g_w; static std::vector<Cls> g_cls; static std::deque<Msg> g_q; static u64 g_focus, g_icon = 0x7001, g_timerId = 100; static bool g_quit;
static Obj* g_qev;  // set while messages wait
struct Tm { u64 h, id, proc; u32 ms; u64 due; }; static std::vector<Tm> g_tm;
static const u64 WB = 0x20010;
static Win* W(u64 h) { std::lock_guard<std::recursive_mutex> l(g_um); size_t i = (size_t)(h - WB) / 16; return h >= WB && i < g_w.size() && !((h - WB) & 15) && !g_w[i]->dead ? g_w[i] : nullptr; }
u64 win_send(u64 h, u32 m, u64 w, u64 l) { Win* x = W(h); return x && x->proc ? guest_call(x->proc, {h, m, w, l}) : 0; }
void win_post(u64 h, u32 m, u64 w, u64 l) { std::lock_guard<std::recursive_mutex> k(g_um); g_q.push_back({h, m, 0, w, l, (u32)(os_nanos() / 1000000), 0, 0, 0}); if (g_qev) obj_signal(g_qev); }
static void timers() { std::lock_guard<std::recursive_mutex> l(g_um); u64 n = os_nanos(); for (auto& t : g_tm) if (n >= t.due) { t.due = n + (u64)t.ms * 1000000; win_post(t.h, 0x113, t.id, t.proc); } }
static bool peek(Msg* o, u64 h, u32 lo, u32 hi, bool take) {
  timers(); std::lock_guard<std::recursive_mutex> l(g_um); for (auto it = g_q.begin(); it != g_q.end(); ++it) { if (h && h != ~0ull && it->h != h) continue; if ((lo || hi) && (it->m < lo || it->m > hi)) continue; *o = *it; if (take) g_q.erase(it); if (g_q.empty()) obj_reset(g_qev); return true; } return false;
}
static void moved(u64 h, i32 x, i32 y, i32 w, i32 hh, u32 fl) {
  Win* v = W(h); if (!v) return; if (fl & 2) x = v->x, y = v->y; if (fl & 1) w = v->w, hh = v->h; bool mv = x != v->x || y != v->y, sz = w != v->w || hh != v->h;
  struct Pos { u64 h, after; i32 x, y, cx, cy; u32 fl, pad; } p{h, 0, x, y, w, hh, fl, 0}; win_send(h, 0x46, 0, (u64)&p); v->x = p.x; v->y = p.y; v->w = p.cx; v->h = p.cy; if (!mv) p.fl |= 2; if (!sz) p.fl |= 1; win_send(h, 0x47, 0, (u64)&p);
}
void win_activate(bool on) { u64 h = 0; { std::lock_guard<std::recursive_mutex> l(g_um); for (size_t i = 0; i < g_w.size(); i++) if (g_w[i]->vis && !g_w[i]->dead) h = WB + i * 16; } if (!h) return; win_send(h, 0x1C, on, 0); win_send(h, 6, on, 0); win_send(h, on ? 7 : 8, 0, 0); g_focus = on ? h : 0; }
std::atomic<bool> g_text{false};
// True while one of the game's text fields is active. Unity compares this with Windows' text input whenever a message about it arrives, so one is sent
bool win_typing() { static bool was; if (g_focus) win_post(g_focus, 0x282, 0, 0); bool t = g_text; if (t != was) rlog("text field %s", t ? "active" : "left"); return was = t; }
// Types a text into the game's input field: what stands there is deleted first
void win_type(const std::string& t) {
  u64 h = g_focus; if (!h) return; auto key = [&](u32 vk, u32 ch) { win_post(h, 0x100, vk, 1); win_post(h, 0x102, ch, 1); win_post(h, 0x101, vk, 0xC0000001u); };
  win_post(h, 0x100, 0x23, 1 | 1 << 24); win_post(h, 0x101, 0x23, 0xC1000001u); for (int i = 0; i < 16; i++) key(8, 8);
  for (char16_t c : to16(t)) if (c >= 32) key(c >= 'a' && c <= 'z' ? c - 32 : c < 128 ? c : 0xE5, c);
}
static void show(u64 h, bool on) { Win* v = W(h); if (!v || v->vis == on) return; v->vis = on; win_send(h, 0x18, on, 0); if (on) { struct { u64 h, a; i32 x, y, cx, cy; u32 fl, pad; } p{h, 0, v->x, v->y, v->w, v->h, 0x43, 0}; win_send(h, 0x47, 0, (u64)&p); win_activate(true); win_send(h, 5, 0, (u64)(u32)(v->w | v->h << 16)); } }
static u64 defProc(u64 h, u32 m, u64 w, u64 l) {
  Win* v = W(h); switch (m) {
    case 0x81: return 1; case 0x10: win_send(h, 2, 0, 0); return 0; case 0x47: { auto* p = (i32*)l; u32 fl = (u32)p[8]; if (v && !(fl & 2)) win_send(h, 3, 0, (u64)(u32)((u16)v->x | v->y << 16)); if (v && !(fl & 1)) win_send(h, 5, 0, (u64)(u32)(v->w | v->h << 16)); return 0; }
    case 0x14: return 1; case 0x0D: return 0; case 0x84: return 1; case 0x20: return 0; case 0x21: return 1; } (void)w; return 0;
}
static u64 create(u32 ex, const wc* c, const wc* t, u32 st, i32 x, i32 y, i32 w, i32 h, u64 par, u64 menu, u64 inst, u64 param) {
  u64 proc = 0; std::u16string n; { std::lock_guard<std::recursive_mutex> l(g_um); if ((u64)c < 65536) { size_t i = (u64)c - 0xC001; if (i < g_cls.size()) n = g_cls[i].name; } else n = c; for (auto& k : g_cls) if (k.name == n) proc = k.proc; }
  if (!proc) { rlog("window of unknown class %s", to8(n).c_str()); proc = thunk_named("DefWindowProcW"); } Win* v = new Win; v->proc = proc; v->cls = n; v->title = t ? t : u""; v->style = st; v->ex = ex; v->x = x == (i32)0x80000000 ? 0 : x; v->y = y == (i32)0x80000000 ? 0 : y; v->w = w == (i32)0x80000000 ? g_dispW : w; v->h = h == (i32)0x80000000 ? g_dispH : h; v->tid = os_tid();
  u64 id; { std::lock_guard<std::recursive_mutex> l(g_um); g_w.push_back(v); id = WB + (g_w.size() - 1) * 16; } rlog("window %llx %s \"%s\" %dx%d at %d,%d", (unsigned long long)id, to8(n).c_str(), to8(v->title).c_str(), v->w, v->h, v->x, v->y);
  struct { u64 param, inst, menu, par; i32 cy, cx, y, x; u32 st, pad; u64 name, cls; u32 ex, pad2; } cs{param, inst, menu, par, v->h, v->w, v->y, v->x, st, 0, (u64)t, (u64)c, ex, 0};
  if (!win_send(id, 0x81, 0, (u64)&cs)) { v->dead = true; return 0; } if ((i32)win_send(id, 1, 0, (u64)&cs) == -1) { v->dead = true; return 0; } if (st & 0x10000000) show(id, true); return id;
}
static u32 rect(u64 h, i32* r, bool client) { Win* v = W(h); if (!v) { if (h == 0x10010) { r[0] = r[1] = 0; r[2] = g_dispW; r[3] = g_dispH; return 1; } os_err(1400); return 0; } r[0] = client ? 0 : v->x; r[1] = client ? 0 : v->y; r[2] = r[0] + v->w; r[3] = r[1] + v->h; return 1; }
static i32 metric(i32 i) { switch (i) { case 0: case 16: case 61: case 78: return g_dispW; case 1: case 17: case 62: case 79: return g_dispH; case 80: return 1; case 81: return 1; case 4: case 5: case 6: case 7: case 8: case 32: case 33: return 0; case 11: case 12: case 13: case 14: return 32; case 49: case 50: return 16; case 36: case 37: return 4; case 43: return 3; case 19: return 1; case 34: return 136; case 35: return 39; case 59: return g_dispW; case 60: return g_dispH; default: return 0; } }
static u32 mode(u32 i, u8* d, bool wide) { if (i != 0 && i < 0xFFFFFFFE) return 0; size_t o = wide ? 64 : 0; u16 z = *(u16*)(d + (wide ? 68 : 36)); (void)z; *(u32*)(d + (wide ? 72 : 40)) = 0x5C0000; (void)o; u32* p = (u32*)(d + (wide ? 168 : 104)); p[0] = 32; p[1] = (u32)g_dispW; p[2] = (u32)g_dispH; p[3] = 0; p[4] = (u32)g_dispHz; return 1; }
static u32 monitor(u32* m, bool wide) { u32 cb = m[0]; i32* r = (i32*)(m + 1); r[0] = r[1] = r[4] = r[5] = 0; r[2] = r[6] = g_dispW; r[3] = r[7] = g_dispH; m[9] = 1; if (wide && cb >= 104) memcpy(m + 10, u"\\\\.\\DISPLAY1", 26); if (!wide && cb >= 72) strcpy((char*)(m + 10), "\\\\.\\DISPLAY1"); return 1; }
#define C(v, ...) for (const char* n : {__VA_ARGS__}) shims()[n] = [](Ctx* c) { c->gpr[0] = (u64)(v); }
static wc* bstr(const wc* s, u32 n) { u8* p = (u8*)w_alloc(n * 2 + 18); *(u32*)(p + 4) = n * 2; wc* q = (wc*)(p + 8); if (s) memcpy(q, s, n * 2); q[n] = 0; return q; }

void reg_user() {
  g_qev = obj_new(O_EVENT); g_qev->manual = true;
  static auto cls = [](u8* c) -> u32 { const wc* n = *(const wc**)(c + 64); std::lock_guard<std::recursive_mutex> l(g_um); g_cls.push_back({*(u64*)(c + 8), (u64)n < 65536 ? u"" : n}); return 0xC000 + (u32)g_cls.size(); };
  DEF("RegisterClassW", [](u8* c) { return cls(c); }); DEF("RegisterClassExW", [](u8* c) { return cls(c); }); DEF("UnregisterClassW", [](u64, u64) -> u32 { return 1; });
  DEF("ImmGetContext", [](u64) -> u64 { return g_text ? 0x7201 : 0; }); DEF("ImmReleaseContext", [](u64, u64) -> u32 { return 1; });
  DEF("ImmAssociateContext", [](u64, u64 c) -> u64 { u64 o = g_text ? 0x7201 : 0; g_text = c != 0; return o; }); DEF("ImmAssociateContextEx", [](u64, u64 c, u32 f) -> u32 { g_text = c || f & 0x10; return 1; });
  DEF("CreateWindowExW", create); DEF("DestroyWindow", [](u64 h) -> u32 { Win* v = W(h); if (!v) return 0; win_send(h, 2, 0, 0); win_send(h, 0x82, 0, 0); v->dead = true; return 1; }); DEF("DefWindowProcW", defProc);
  DEF("ShowWindow", [](u64 h, i32 c) -> u32 { Win* v = W(h); if (!v) return 0; bool was = v->vis; show(h, c != 0); return was; }); DEF("UpdateWindow", [](u64 h) -> u32 { win_send(h, 0xF, 0, 0); return 1; }); DEF("IsWindowVisible", [](u64 h) -> u32 { Win* v = W(h); return v && v->vis; });
  DEF("SetWindowPos", [](u64 h, u64, i32 x, i32 y, i32 w, i32 hh, u32 f) -> u32 { if (!W(h)) return 0; if ((f & 3) != 3) moved(h, x, y, w, hh, f); if (f & 0x40) show(h, true); if (f & 0x80) show(h, false); return 1; });
  DEF("GetClientRect", [](u64 h, i32* r) { return rect(h, r, true); }); DEF("GetWindowRect", [](u64 h, i32* r) { return rect(h, r, false); }); DEF("DwmGetWindowAttribute", [](u64 h, u32 a, i32* r, u32 n) -> i32 { if (a == 9 && n >= 16 && rect(h, r, false)) return 0; return (i32)0x80070057; });
  DEF("GetWindowPlacement", [](u64 h, i32* p) -> u32 { Win* v = W(h); if (!v) return 0; memset(p + 1, 0, 40); p[2] = v->vis ? 1 : 0; p[7] = v->x; p[8] = v->y; p[9] = v->x + v->w; p[10] = v->y + v->h; return 1; });
  static auto getL = [](u64 h, i32 i) -> u64 { Win* v = W(h); if (!v) return 0; if (i == -16) return v->style | (v->vis ? 0x10000000u : 0); if (i == -20) return v->ex; if (i == -4) return v->proc; std::lock_guard<std::recursive_mutex> l(g_um); return v->data[i]; };
  static auto setL = [](u64 h, i32 i, u64 x) -> u64 { u64 o = getL(h, i); Win* v = W(h); if (!v) return 0; os_err(0); if (i == -16) v->style = (u32)x; else if (i == -20) v->ex = (u32)x; else if (i == -4) v->proc = x; else { std::lock_guard<std::recursive_mutex> l(g_um); v->data[i] = x; } return o; };
  DEF("GetWindowLongPtrW", [](u64 h, i32 i) { return getL(h, i); }); DEF("GetWindowLongA", [](u64 h, i32 i) -> u32 { return (u32)getL(h, i); }); DEF("SetWindowLongPtrW", [](u64 h, i32 i, u64 v) { return setL(h, i, v); }); DEF("SetWindowLongPtrA", [](u64 h, i32 i, u64 v) { return setL(h, i, v); }); DEF("SetWindowLongA", [](u64 h, i32 i, i32 v) -> u32 { return (u32)setL(h, i, (u64)(i64)v); });
  DEF("SetWindowTextW", [](u64, const wc*) -> u32 { return 1; }); DEF("SetWindowTextA", [](u64, const char*) -> u32 { return 1; });
  DEF("PeekMessageA", [](Msg* m, u64 h, u32 a, u32 b, u32 f) -> u32 { return peek(m, h, a, b, f & 1); }); DEF("PeekMessageW", [](Msg* m, u64 h, u32 a, u32 b, u32 f) -> u32 { return peek(m, h, a, b, f & 1); });
  DEF("GetMessageA", [](Msg* m, u64 h, u32 a, u32 b) -> i32 { for (;;) { if (peek(m, h, a, b, true)) return m->m != 0x12; w_wait_objs(1, &g_qev, false, 20, false); } });
  DEF("DispatchMessageA", [](Msg* m) -> u64 { if (m->m == 0x113 && m->l) return guest_call(m->l, {m->h, m->m, m->w, m->t}); return win_send(m->h, m->m, m->w, m->l); }); DEF("DispatchMessageW", [](Msg* m) -> u64 { return win_send(m->h, m->m, m->w, m->l); });
  DEF("SendMessageW", win_send); DEF("SendMessageA", win_send); DEF("SendMessageTimeoutA", [](u64 h, u32 m, u64 w, u64 l, u32, u32, u64* r) -> u64 { u64 x = win_send(h, m, w, l); if (r) *r = x; return 1; }); DEF("PostMessageA", [](u64 h, u32 m, u64 w, u64 l) -> u32 { win_post(h, m, w, l); return 1; }); DEF("PostMessageW", [](u64 h, u32 m, u64 w, u64 l) -> u32 { win_post(h, m, w, l); return 1; });
  DEF("PostQuitMessage", [](i32 c) { win_post(0, 0x12, (u64)c, 0); }); DEF("RegisterWindowMessageA", [](const char*) -> u32 { static u32 k = 0xC100; return k++; });
  DEF("MsgWaitForMultipleObjects", [](u32 n, u64* h, u32 all, u32 ms, u32) -> u32 { Obj* o[64]; u32 k = 0; for (; k < n && k < 63; k++) if (!(o[k] = h_get(h[k]))) break; u32 r = ~0u; if (k == n) { o[n] = g_qev; r = w_wait_objs((int)n + 1, o, all && n, ms, false); } while (k--) obj_unref(o[k]); return r; });
  DEF("SetTimer", [](u64 h, u64 id, u32 ms, u64 p) -> u64 { std::lock_guard<std::recursive_mutex> l(g_um); if (!h) id = g_timerId++; for (auto& t : g_tm) if (t.h == h && t.id == id) { t.ms = ms; t.proc = p; t.due = os_nanos() + (u64)ms * 1000000; return id; } g_tm.push_back({h, id, p, ms, os_nanos() + (u64)ms * 1000000}); return id ? id : 1; });
  DEF("KillTimer", [](u64 h, u64 id) -> u32 { std::lock_guard<std::recursive_mutex> l(g_um); for (size_t i = 0; i < g_tm.size(); i++) if (g_tm[i].h == h && g_tm[i].id == id) { g_tm.erase(g_tm.begin() + (long)i); return 1; } return 0; });
  DEF("GetActiveWindow", []() { return g_focus; }); DEF("GetFocus", []() { return g_focus; }); DEF("GetForegroundWindow", []() { return g_focus; }); DEF("SetFocus", [](u64 h) { u64 o = g_focus; g_focus = h; return o; });
  static auto msgbox = [](const std::string& t, const std::string& c) -> u32 { rlog("MESSAGE BOX \"%s\": %s", c.c_str(), t.c_str()); return 1; }; DEF("MessageBoxW", [](u64, const wc* t, const wc* c, u32) { return msgbox(to8(t), to8(c)); }); DEF("MessageBoxA", [](u64, const char* t, const char* c, u32) { return msgbox(t ? t : "", c ? c : ""); });

  DEF("GetSystemMetrics", metric); DEF("GetSystemMetricsForDpi", [](i32 i, u32) { return metric(i); }); DEF("GetDpiForWindow", [](u64) -> u32 { return 96; }); DEF("GetDpiForMonitor", [](u64, u32, u32* x, u32* y) -> i32 { *x = *y = 96; return 0; });
  DEF("EnumDisplaySettingsA", [](u64, u32 i, u8* d) { return mode(i, d, false); }); DEF("EnumDisplaySettingsW", [](u64, u32 i, u8* d) { return mode(i, d, true); }); DEF("GetMonitorInfoA", [](u64, u32* m) { return monitor(m, false); }); DEF("GetMonitorInfoW", [](u64, u32* m) { return monitor(m, true); });
  DEF("EnumDisplayMonitors", [](u64, u64, u64 cb, u64 p) -> u32 { i32 r[4] = {0, 0, g_dispW, g_dispH}; guest_call(cb, {0x10001, 0, (u64)r, p}); return 1; });
  DEF("EnumDisplayDevicesA", [](u64 dev, u32 i, u8* d, u32) -> u32 { if (i) return 0; memset(d + 4, 0, 420); strcpy((char*)d + 4, dev ? "\\\\.\\DISPLAY1\\Monitor0" : "\\\\.\\DISPLAY1"); strcpy((char*)d + 36, "Screen"); *(u32*)(d + 164) = 5; return 1; });
  DEF("SystemParametersInfoW", [](u32 a, u32, i32* p, u32) -> u32 { if (a == 48 && p) { p[0] = p[1] = 0; p[2] = g_dispW; p[3] = g_dispH; } else if (a == 104 && p) *p = 3; else if (p && a != 20) *p = 0; return 1; }); shims()["SystemParametersInfoA"] = shims()["SystemParametersInfoW"];
  DEF("AdjustWindowRectEx", [](i32*, u32, u32, u32) -> u32 { return 1; }); DEF("AdjustWindowRectExForDpi", [](i32*, u32, u32, u32, u32) -> u32 { return 1; });
  static auto toC = [](u64 h, i32* p, i32 s) -> u32 { Win* v = W(h); if (!v) return 0; p[0] += s * v->x; p[1] += s * v->y; return 1; }; DEF("ScreenToClient", [](u64 h, i32* p) { return toC(h, p, -1); }); DEF("ClientToScreen", [](u64 h, i32* p) { return toC(h, p, 1); });
  DEF("GetCursorPos", [](i32* p) -> u32 { p[0] = g_dispW / 2; p[1] = g_dispH / 2; return 1; }); DEF("PtInRect", [](i32* r, i64 p) -> u32 { i32 x = (i32)p, y = (i32)(p >> 32); return x >= r[0] && x < r[2] && y >= r[1] && y < r[3]; }); DEF("OffsetRect", [](i32* r, i32 x, i32 y) -> u32 { r[0] += x; r[2] += x; r[1] += y; r[3] += y; return 1; }); DEF("CopyRect", [](i32* a, i32* b) -> u32 { memcpy(a, b, 16); return 1; });
  DEF("GetRawInputDeviceList", [](u64, u32* n, u32) -> u32 { if (n) *n = 0; return 0; }); DEF("GetKeyboardLayoutNameW", [](wc* o) -> u32 { memcpy(o, u"00000409", 18); return 1; }); DEF("GetPointerDevices", [](u32* n, u64) -> u32 { *n = 0; return 1; });
  DEF("GetUserObjectInformationW", [](u64, i32, u32* p, u32 n, u32* r) -> u32 { if (p) memset(p, 0, n); if (p && n >= 12) p[2] = 1; if (r) *r = 12; return 1; }); shims()["GetUserObjectInformationA"] = shims()["GetUserObjectInformationW"];
  DEF("wsprintfW", [](wc* o, const wc* f) -> i32 { memcpy(o, f, wlen(f) * 2 + 2); rlog("wsprintfW is not formatted: %s", to8(f).c_str()); return (i32)wlen(f); });
  C(0x10001, "MonitorFromRect", "MonitorFromWindow", "MonitorFromPoint"); C(0x10010, "GetDesktopWindow"); C(g_icon, "LoadCursorA", "LoadCursorW", "LoadIconA", "LoadIconW", "LoadImageW", "SetCursor", "GetDC", "GetThreadDesktop", "GetProcessWindowStation"); C(0x4090409, "GetKeyboardLayout"); C(500, "GetDoubleClickTime", "GetCaretBlinkTime");
  C(1, "ReleaseDC", "AllowSetForegroundWindow", "SetForegroundWindow", "TranslateMessage", "ClipCursor", "DestroyCursor", "DestroyIcon", "ShowCursor", "ValidateRect", "ReleaseCapture", "SetCursorPos", "RegisterRawInputDevices", "TrackMouseEvent", "RegisterTouchWindow", "EnableNonClientDpiScaling", "EnumWindows", "UnregisterDeviceNotification", "RegisterDeviceNotificationW", "OpenClipboard", "CloseClipboard", "EmptyClipboard");
  C(50, "GetDisplayConfigBufferSizes", "QueryDisplayConfig", "DisplayConfigGetDeviceInfo");
  C(0, "IsIconic", "SetCapture", "DragDetect", "GetParent", "GetAsyncKeyState", "GetKeyState", "MapVirtualKeyA", "MapVirtualKeyW", "MapVirtualKeyExA", "ToUnicode", "GetKeyNameTextW", "GetMessageExtraInfo", "GetRawInputData", "SetClipboardData", "GetClipboardData", "IsClipboardFormatAvailable", "SendDlgItemMessageW", "SetDlgItemTextA", "SetDlgItemTextW", "EndDialog", "DialogBoxParamW", "GetPointerTouchInfoHistory", "GetPointerTouchInfo", "GetPointerType", "GetPointerPenInfo", "DwmSetWindowAttribute", "FindWindowA", "SystemParametersInfoForDpi");
  C(~0u, "GetRawInputDeviceInfoW");

  // text input method, versions, certificates, web requests, media files, HID, pictures of the old OpenGL kind: none
  C(0, "ImmGetCompositionStringW", "ImmGetConversionStatus", "ImmNotifyIME", "ImmSetCompositionStringW", "GetFileVersionInfoA", "GetFileVersionInfoSizeA", "VerQueryValueA",
    "CertAddEncodedCertificateToStore", "CertCloseStore", "CertFreeCertificateChain", "CertFreeCertificateContext", "CertGetCertificateChain", "CertOpenStore", "CertVerifyCertificateChainPolicy",
    "WinHttpAddRequestHeaders", "WinHttpCloseHandle", "WinHttpConnect", "WinHttpCrackUrl", "WinHttpGetIEProxyConfigForCurrentUser", "WinHttpOpen", "WinHttpOpenRequest", "WinHttpQueryDataAvailable", "WinHttpQueryHeaders", "WinHttpReadData", "WinHttpReceiveResponse", "WinHttpSendRequest", "WinHttpSetOption", "WinHttpSetStatusCallback",
    "HidD_FreePreparsedData", "HidD_GetAttributes", "HidD_GetHidGuid", "HidD_GetManufacturerString", "HidD_GetPreparsedData", "HidD_GetProductString", "HidD_GetSerialNumberString", "HidP_GetButtonCaps", "HidP_GetCaps", "HidP_GetData", "HidP_GetValueCaps", "HidP_MaxDataListLength", "HidP_SetUsageValue", "HidP_SetUsages", "SetupDiDestroyDeviceInfoList", "SetupDiEnumDeviceInfo", "SetupDiEnumDeviceInterfaces", "SetupDiGetDeviceInterfaceDetailW",
    "glBindTexture", "glGetIntegerv", "glTexSubImage2D", "wglCreateContext", "wglDeleteContext", "wglGetCurrentContext", "wglGetCurrentDC", "wglGetProcAddress", "wglMakeCurrent", "ChoosePixelFormat", "SetPixelFormat", "SwapBuffers", "if_nametoindex",
    "waveInGetNumDevs", "waveOutGetNumDevs", "AvRevertMmThreadCharacteristics", "FlushProcessWriteBuffers", "GetCurrentProcessorNumber", "UnhandledExceptionFilter");
  C(0x5E7D1, "SetupDiGetClassDevsA"); DEF("GetDeviceCaps", [](u64, i32 i) -> i32 { switch (i) { case 8: case 118: return g_dispW; case 10: case 117: return g_dispH; case 12: return 32; case 14: return 1; case 116: return g_dispHz; case 88: case 90: return 96; } return 0; }); C(2, "waveInAddBuffer", "waveInClose", "waveInGetDevCapsA", "waveInGetDevCapsW", "waveInOpen", "waveInPrepareHeader", "waveInReset", "waveInStart", "waveInUnprepareHeader", "waveOutClose", "waveOutGetDevCapsA", "waveOutGetDevCapsW", "waveOutGetPosition", "waveOutOpen", "waveOutPrepareHeader", "waveOutReset", "waveOutUnprepareHeader", "waveOutWrite");
  C(0x80004001, "MFCreateAlignedMemoryBuffer", "MFCreateMediaType", "MFCreateMemoryBuffer", "MFCreateSample", "MFShutdown", "MFStartup", "PropVariantToStringAlloc", "CoCreateFreeThreadedMarshaler", "RoGetActivationFactory", "RoActivateInstance", "RoGetAgileReference"); C(1, "AvSetMmThreadCharacteristicsA", "AreFileApisANSI"); C(15700, "GetCurrentPackageId"); C(232, "GetIfEntry", "GetAdaptersAddresses", "GetNetworkParams");

  // network: start-up works, every connection fails
  DEF("ws2_32.dll!#115", [](u32 v, u8* d) -> i32 { memset(d, 0, 408); ((u16*)d)[0] = (u16)v; ((u16*)d)[1] = 0x0202; return 0; });
  C(0, "ws2_32.dll!#116", "ws2_32.dll!#3", "ws2_32.dll!#22", "ws2_32.dll!#112", "ws2_32.dll!#151", "ws2_32.dll!#51", "ws2_32.dll!#52", "ws2_32.dll!#53", "freeaddrinfo", "inet_ntop", "inet_pton", "WSACreateEvent", "WSACloseEvent", "WSASetEvent", "WSAResetEvent"); C(10050, "ws2_32.dll!#111");
  C(~0ull, "ws2_32.dll!#23", "WSASocketA", "WSASocketW", "ws2_32.dll!#1"); C(~0u, "ws2_32.dll!#2", "ws2_32.dll!#4", "ws2_32.dll!#5", "ws2_32.dll!#6", "ws2_32.dll!#7", "ws2_32.dll!#10", "ws2_32.dll!#11", "ws2_32.dll!#13", "ws2_32.dll!#16", "ws2_32.dll!#17", "ws2_32.dll!#18", "ws2_32.dll!#19", "ws2_32.dll!#20", "ws2_32.dll!#21", "ws2_32.dll!#103", "ws2_32.dll!#108", "WSAEnumNetworkEvents", "WSAEventSelect", "WSAIoctl", "WSAPoll", "WSARecv", "WSARecvFrom", "WSASend", "WSASendDisconnect", "WSAWaitForMultipleEvents"); C(11001, "getaddrinfo", "getnameinfo");
  static auto sw16 = [](u32 v) -> u32 { return (v >> 8 & 255) | (v & 255) << 8; }; static auto sw32 = [](u32 v) -> u32 { return v >> 24 | (v >> 8 & 0xff00) | (v & 0xff00) << 8 | v << 24; }; DEF("ws2_32.dll!#9", [](u32 v) { return sw16(v); }); DEF("ws2_32.dll!#15", [](u32 v) { return sw16(v); }); DEF("ws2_32.dll!#8", [](u32 v) { return sw32(v); }); DEF("ws2_32.dll!#14", [](u32 v) { return sw32(v); }); DEF("ws2_32.dll!#57", [](char* o, i32 n) -> i32 { if (n > 8) strcpy(o, "android"); return 0; }); DEF("ws2_32.dll!#12", [](u32) -> const char* { return "0.0.0.0"; });

  // COM basics and OLE strings
  C(0, "CoInitialize", "CoInitializeEx", "RoInitialize", "CoSetProxyBlanket", "CoUninitialize", "RoUninitialize", "RoSetErrorReportingFlags"); DEF("CoGetContextToken", [](u64* p) -> i32 { *p = 1; return 0; }); DEF("CoGetApartmentType", [](u32* a, u32* b) -> i32 { *a = 1; *b = 0; return 0; });
  DEF("CoCreateGuid", [](u8* g) -> i32 { os_random(g, 16); g[7] = (g[7] & 15) | 64; g[8] = (g[8] & 63) | 128; return 0; }); DEF("PropVariantClear", [](u64* v) -> i32 { if ((v[0] & 0xFFFF) == 31 || (v[0] & 0xFFFF) == 30) w_free((void*)v[1]); if ((v[0] & 0xFFFF) == 65) w_free((void*)v[2]); memset(v, 0, 24); return 0; }); DEF("PropVariantCopy", [](u64* d, u64* s) -> i32 { memcpy(d, s, 24); return 0; });
  DEF("StringFromGUID2", [](u32* g, wc* o, i32 n) -> i32 { if (n < 39) return 0; u8* b = (u8*)g; u16* h = (u16*)g; char t[64]; snprintf(t, sizeof t, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g[0], h[2], h[3], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]); std::u16string s = to16(t); memcpy(o, s.c_str(), 78); return 39; });
  DEF("oleaut32.dll!#2", [](const wc* s) -> wc* { return s ? bstr(s, (u32)wlen(s)) : nullptr; }); DEF("oleaut32.dll!#6", [](wc* s) { if (s) w_free((u8*)s - 8); }); DEF("oleaut32.dll!#7", [](wc* s) -> u32 { return s ? ((u32*)s)[-1] / 2 : 0; }); DEF("oleaut32.dll!#8", [](u64* v) { memset(v, 0, 24); }); DEF("oleaut32.dll!#9", [](u64* v) -> i32 { memset(v, 0, 24); return 0; });
  C(0, "oleaut32.dll!#15"); C(0x80004001, "oleaut32.dll!#12", "oleaut32.dll!#16", "oleaut32.dll!#17", "oleaut32.dll!#19", "oleaut32.dll!#20", "oleaut32.dll!#23", "oleaut32.dll!#24", "oleaut32.dll!#77");
}
