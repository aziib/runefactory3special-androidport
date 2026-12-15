// Sound: the Windows audio interfaces (WASAPI) over one 48 kHz stereo float output that the host pulls from.
#include "win.h"
#include <algorithm>
#include <cmath>
#include <mutex>
static const int RATE = 48000, STEP = 480;  // the host asks for sound in 10 ms steps, like the Windows mixer
struct Stream { u32 rate = RATE, ch = 2, bits = 32, frame = 8, cap = 0; bool flt = true, run = false; std::vector<u8> ring; u64 wr = 0, rd = 0; double frac = 0; u64 ev = 0; std::vector<u8> tmp; };
static std::mutex g_am; static std::vector<Stream*> g_st;
enum { A_ENUM, A_DEV, A_COLL, A_PROP, A_CLIENT, A_RENDER, A_CLOCK, A_VOL, A_ENDP, A_N };
struct Com { u64* vt; std::atomic<int> ref{1}; int kind; Stream* s = nullptr; };
static u64* g_vt[A_N];
static u64 com(int k, Stream* s = nullptr) { Com* c = new Com; c->vt = g_vt[k]; c->kind = k; c->s = s; return (u64)c; }
static const u32 NOIF = 0x80004002, FAIL_FMT = 0x88890008;
static void mixFormat(u8* f) { memset(f, 0, 40); u16* h = (u16*)f; u32* d = (u32*)f; h[0] = 0xFFFE; h[1] = 2; d[1] = RATE; d[2] = RATE * 8; h[6] = 8; h[7] = 32; h[8] = 22; h[9] = 32; d[5] = 3; static const u8 g[16] = {3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71}; memcpy(f + 24, g, 16); }
static bool parse(const u8* f, Stream& s) { const u16* h = (const u16*)f; const u32* d = (const u32*)f; u32 tag = h[0]; if (tag == 0xFFFE) tag = d[6]; s.ch = h[1]; s.rate = d[1]; s.frame = h[6]; s.bits = h[7]; s.flt = tag == 3; return (tag == 3 && s.bits == 32) || (tag == 1 && (s.bits == 16 || s.bits == 32)); }
// called by the host's sound thread: n frames of stereo float
void audio_pull(float* o, int n) {
  memset(o, 0, (size_t)n * 8); std::lock_guard<std::mutex> l(g_am);
  for (Stream* s : g_st) {
    if (!s->run) continue; double step = (double)s->rate / RATE;
    auto at = [&](u64 f, u32 c) -> float { if (f >= s->wr) return 0; const u8* p = &s->ring[(size_t)(f % s->cap) * s->frame + c * s->bits / 8]; if (s->flt) { float v; memcpy(&v, p, 4); return v; } if (s->bits == 16) { int16_t v; memcpy(&v, p, 2); return v / 32768.f; } i32 v; memcpy(&v, p, 4); return (float)v / 2147483648.f; };
    for (int i = 0; i < n; i++) { if (s->rd >= s->wr) break; float t = (float)s->frac; for (int c = 0; c < 2; c++) { u32 k = std::min<u32>((u32)c, s->ch - 1); float v = at(s->rd, k); if (t) v += (at(s->rd + 1, k) - v) * t; if (s->ch >= 6) v += 0.7f * at(s->rd, 2) + 0.7f * at(s->rd, 4 + (u32)c); o[2 * i + c] += v; } s->frac += step; u64 w = (u64)s->frac; s->rd += w; s->frac -= (double)w; }
    if (s->rd > s->wr) s->rd = s->wr; if (s->ev) { Held e(s->ev, O_EVENT); if (e) obj_signal(e.o); }
  }
  for (int i = 0; i < n * 2; i++) o[i] = std::max(-1.f, std::min(1.f, o[i]));
}
void os_audio();  // host: starts calling audio_pull
template <class F> static void M(int k, int i, F f) { if (!g_vt[k]) g_vt[k] = (u64*)w_alloc(40 * 8); g_vt[k][i] = thunk_new("audio " + std::to_string(k) + "." + std::to_string(i), mk(+f)); }
static u32 init(Com* c, u32 mode, u32 flags, i64 dur, const u8* f) { if (mode) return FAIL_FMT; std::lock_guard<std::mutex> l(g_am); Stream* s = c->s; if (s->cap) return 0x88890002; if (!parse(f, *s)) return FAIL_FMT; u32 n = (u32)(dur * s->rate / 10000000); s->cap = std::max(n, s->rate * 3 / 100); s->ring.assign((size_t)s->cap * s->frame, 0); g_st.push_back(s); rlog("sound stream: %u Hz, %u channels, %u bits, %u frames, flags %x", s->rate, s->ch, s->bits, s->cap, flags); static std::once_flag o; std::call_once(o, os_audio); return 0; }

void reg_audio() {
  for (int k = 0; k < A_N; k++) {
    for (int i = 3; i < 24; i++) M(k, i, [](Com* c) -> u32 { rlog("sound interface %d: function not handled", c->kind); return 0x80004001; });
    M(k, 0, [](Com* c, const u32* iid, u64* o) -> u32 { u32 i = iid[0]; *o = 0; if (c->kind == A_DEV && i == 0x1BE09788) { *o = com(A_ENDP); return 0; } static const u32 own[A_N][4] = {{0xA95664D2}, {0xD666063F}, {0x0BD7A1BE}, {0x886D8EEB}, {0x1CB9AD4C, 0x726778CD, 0x7ED4EE07}, {0xF294ACFC}, {0xCD63314F}, {0x87CE5498, 0x93014887}, {0x1BE09788}}; bool ok = i == 0; for (u32 x : own[c->kind]) ok |= x && x == i; if (!ok) return NOIF; c->ref++; *o = (u64)c; return 0; });
    M(k, 1, [](Com* c) -> u32 { return (u32)++c->ref; });
    M(k, 2, [](Com* c) -> u32 { int r = --c->ref; if (!r) { if (c->kind == A_CLIENT) { std::lock_guard<std::mutex> l(g_am); c->s->run = false; c->s->ev = 0; g_st.erase(std::remove(g_st.begin(), g_st.end(), c->s), g_st.end()); } delete c; } return (u32)r; });
  }
  M(A_ENUM, 3, [](Com*, u32, u32, u64* o) -> u32 { *o = com(A_COLL); return 0; }); M(A_ENUM, 4, [](Com*, u32 flow, u32, u64* o) -> u32 { *o = 0; if (flow == 1) return 0x80070490; *o = com(A_DEV); return 0; }); M(A_ENUM, 5, [](Com*, const wc*, u64* o) -> u32 { *o = com(A_DEV); return 0; }); M(A_ENUM, 6, [](Com*, u64) -> u32 { return 0; }); M(A_ENUM, 7, [](Com*, u64) -> u32 { return 0; });
  M(A_COLL, 3, [](Com*, u32* n) -> u32 { *n = 1; return 0; }); M(A_COLL, 4, [](Com*, u32 i, u64* o) -> u32 { *o = 0; if (i) return 0x80070057; *o = com(A_DEV); return 0; }); M(A_ENDP, 3, [](Com*, u32* f) -> u32 { *f = 0; return 0; });
  M(A_DEV, 3, [](Com*, const u32* iid, u32, u64, u64* o) -> u32 { *o = 0; if (iid[0] == 0x1CB9AD4C || iid[0] == 0x726778CD || iid[0] == 0x7ED4EE07) { *o = com(A_CLIENT, new Stream); return 0; } rlog("sound device has no interface %08x", iid[0]); return NOIF; });
  M(A_DEV, 4, [](Com*, u32, u64* o) -> u32 { *o = com(A_PROP); return 0; }); static const wc ID[] = u"{0.0.0.00000000}.{android}"; M(A_DEV, 5, [](Com*, u64* o) -> u32 { void* p = w_alloc(sizeof ID); memcpy(p, ID, sizeof ID); *o = (u64)p; return 0; }); M(A_DEV, 6, [](Com*, u32* s) -> u32 { *s = 1; return 0; });
  M(A_PROP, 3, [](Com*, u32* n) -> u32 { *n = 0; return 0; }); M(A_PROP, 5, [](Com*, const u32* key, u64* v) -> u32 { memset(v, 0, 24); if (key[0] == 0xA45C254E || key[0] == 0xB3F8FA53 || key[0] == 0x026E516E) { static const wc n[] = u"Speakers"; void* p = w_alloc(sizeof n); memcpy(p, n, sizeof n); v[0] = 31; v[1] = (u64)p; } else if (key[0] == 0xF19F064D) { u8* p = (u8*)w_alloc(40); mixFormat(p); v[0] = 65; v[1] = 40; v[2] = (u64)p; } return 0; });

  M(A_CLIENT, 3, [](Com* c, u32 mode, u32 fl, i64 dur, i64, const u8* f, u64) -> u32 { return init(c, mode, fl, dur, f); }); M(A_CLIENT, 4, [](Com* c, u32* n) -> u32 { *n = c->s->cap; return 0; }); M(A_CLIENT, 5, [](Com*, i64* t) -> u32 { *t = 100000; return 0; });
  M(A_CLIENT, 6, [](Com* c, u32* n) -> u32 { std::lock_guard<std::mutex> l(g_am); *n = (u32)(c->s->wr - c->s->rd); return 0; });
  M(A_CLIENT, 7, [](Com*, u32 mode, const u8* f, u64* o) -> u32 { if (o) *o = 0; if (mode) return FAIL_FMT; Stream t; if (parse(f, t) && t.rate == RATE) return 0; if (o) { u8* p = (u8*)w_alloc(40); mixFormat(p); *o = (u64)p; return 1; } return FAIL_FMT; });
  M(A_CLIENT, 8, [](Com*, u64* o) -> u32 { u8* p = (u8*)w_alloc(40); mixFormat(p); *o = (u64)p; return 0; }); M(A_CLIENT, 9, [](Com*, i64* a, i64* b) -> u32 { if (a) *a = 100000; if (b) *b = 30000; return 0; });
  M(A_CLIENT, 10, [](Com* c) -> u32 { std::lock_guard<std::mutex> l(g_am); c->s->run = true; return 0; }); M(A_CLIENT, 11, [](Com* c) -> u32 { std::lock_guard<std::mutex> l(g_am); c->s->run = false; return 0; }); M(A_CLIENT, 12, [](Com* c) -> u32 { std::lock_guard<std::mutex> l(g_am); c->s->rd = c->s->wr = 0; c->s->frac = 0; return 0; });
  M(A_CLIENT, 13, [](Com* c, u64 h) -> u32 { std::lock_guard<std::mutex> l(g_am); c->s->ev = h; return 0; });
  M(A_CLIENT, 14, [](Com* c, const u32* iid, u64* o) -> u32 { *o = 0; int k = iid[0] == 0xF294ACFC ? A_RENDER : iid[0] == 0xCD63314F ? A_CLOCK : iid[0] == 0x87CE5498 || iid[0] == 0x93014887 ? A_VOL : -1; if (k < 0) { rlog("sound stream has no interface %08x", iid[0]); return NOIF; } *o = com(k, c->s); return 0; });
  M(A_CLIENT, 15, [](Com*, u32, u32* o) -> u32 { *o = 0; return 0; }); M(A_CLIENT, 16, [](Com*, u64) -> u32 { return 0; }); M(A_CLIENT, 18, [](Com*, u64, u32* a, u32* b, u32* c, u32* d) -> u32 { *a = *b = *c = *d = STEP; return 0; }); M(A_CLIENT, 20, [](Com* c, u32 fl, u32 per, const u8* f, u64) -> u32 { return init(c, 0, fl, (i64)per * 2 * 10000000 / RATE, f); });
  M(A_RENDER, 3, [](Com* c, u32 n, u64* o) -> u32 { std::lock_guard<std::mutex> l(g_am); Stream* s = c->s; *o = 0; if (n > s->cap - (s->wr - s->rd)) return 0x88890006; s->tmp.resize((size_t)std::max(n, 1u) * s->frame); *o = (u64)s->tmp.data(); return 0; });
  M(A_RENDER, 4, [](Com* c, u32 n, u32 fl) -> u32 { std::lock_guard<std::mutex> l(g_am); Stream* s = c->s; if ((size_t)n * s->frame > s->tmp.size()) return 0x88890005; if (fl & 2) memset(s->tmp.data(), 0, s->tmp.size()); for (u32 i = 0; i < n;) { u32 at = (u32)(s->wr % s->cap), k = std::min(n - i, s->cap - at); memcpy(&s->ring[(size_t)at * s->frame], &s->tmp[(size_t)i * s->frame], (size_t)k * s->frame); s->wr += k; i += k; } return 0; });
  M(A_CLOCK, 3, [](Com* c, u64* f) -> u32 { *f = c->s->rate; return 0; }); M(A_CLOCK, 4, [](Com* c, u64* p, u64* q) -> u32 { std::lock_guard<std::mutex> l(g_am); *p = c->s->rd; if (q) *q = os_nanos() / 100; return 0; }); M(A_CLOCK, 5, [](Com*, u32* f) -> u32 { *f = 0; return 0; });
  for (int i : {3, 5}) M(A_VOL, i, [](Com*, u64) -> u32 { return 0; }); M(A_VOL, 4, [](Com*, u64 p) -> u32 { if (p) *(float*)p = 1; return 0; }); M(A_VOL, 6, [](Com*, u64 p) -> u32 { if (p) *(u32*)p = 0; return 0; });
  DEF("CoCreateInstance", [](const u32* c, u64, u32, const u32*, u64* o) -> u32 { *o = 0; if (c[0] == 0xBCDE0395) { *o = com(A_ENUM); return 0; } rlog("no object of class %08x", c[0]); return 0x80040154; });
}
