// Unpacks single pictures for the second screen from the game's own Unity bundles.
#include "second.h"
#include <algorithm>
#include <cstdio>
struct Art { const char* name; const char* file; int w, h, fmt; u32 at, size; };
static const Art ART[] = {
#include "second_art.inc"
};
static bool lz4(const u8* s, size_t n, u8* d, size_t m) {
  const u8 *e = s + n; u8 *o = d, *oe = d + m;
  while (s < e) {
    u32 t = *s++; size_t l = t >> 4; if (l == 15) { u8 c; do { if (s >= e) return false; c = *s++; l += c; } while (c == 255); }
    if (l > (size_t)(e - s) || l > (size_t)(oe - o)) return false; memcpy(o, s, l); s += l; o += l; if (s >= e) break;
    if (e - s < 2) return false; size_t f = s[0] | s[1] << 8; s += 2; if (!f || f > (size_t)(o - d)) return false;
    l = (t & 15) + 4; if ((t & 15) == 15) { u8 c; do { if (s >= e) return false; c = *s++; l += c; } while (c == 255); }
    if (l > (size_t)(oe - o)) return false; const u8* q = o - f; while (l--) *o++ = *q++;
  }
  return o == oe;
}
static u32 be(const u8* p, int n) { u32 v = 0; while (n--) v = v << 8 | *p++; return v; }
// Bytes [at, at + size) of the bundle's unpacked contents
static bool part(const std::string& path, u32 at, u32 size, std::vector<u8>& out) {
  FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; bool ok = false; std::vector<u8> h(512), t, info; size_t n = fread(h.data(), 1, 512, f);
  do {
    if (n < 64 || memcmp(h.data(), "UnityFS", 8)) break; u32 ver = be(&h[8], 4); size_t p = 12; for (int i = 0; i < 2; i++) { while (p < n && h[p]) p++; p++; } if (p + 24 > n) break;
    u32 cs = be(&h[p + 8], 4), us = be(&h[p + 12], 4), fl = be(&h[p + 16], 4); p += 20; if (ver >= 7) p = (p + 15) & ~size_t(15); if (cs > 16 << 20 || us > 16 << 20) break;
    t.resize(cs); info.resize(us); if (fl & 0x80) fseek(f, -(long)cs, SEEK_END); else { fseek(f, (long)p, SEEK_SET); p += cs; } if (fread(t.data(), 1, cs, f) != cs) break; if (fl & 0x200) p = (p + 15) & ~size_t(15);
    int c = fl & 63; if (c == 0) info = t; else if (c != 2 && c != 3) break; else if (!lz4(t.data(), cs, info.data(), us)) break;
    if (us < 20) break; u32 k = be(&info[16], 4); if ((u64)k * 10 + 20 > us) break; u64 o = 0, q = p; out.assign(size, 0); ok = true; std::vector<u8> raw, pk;
    for (u32 i = 0; i < k && ok; i++) {
      const u8* b = &info[20 + 10 * i]; u32 u = be(b, 4), z = be(b + 4, 4), g = be(b + 8, 2) & 63;
      if (o < (u64)at + size && o + u > at) { if (u > 64 << 20 || z > 64 << 20) { ok = false; break; } pk.resize(z); raw.resize(u); fseek(f, (long)q, SEEK_SET); ok = fread(pk.data(), 1, z, f) == z; if (ok) { if (g == 0) raw = pk; else ok = (g == 2 || g == 3) && lz4(pk.data(), z, raw.data(), u); }
        if (ok && raw.size() >= u) { u64 x = std::max<u64>(o, at), y = std::min<u64>(o + u, (u64)at + size); memcpy(&out[x - at], &raw[x - o], y - x); } }
      o += u; q += z;
    }
    ok = ok && o >= (u64)at + size;
  } while (false);
  fclose(f); return ok;
}
static u32 rgb(u32 c, int& r, int& g, int& b) { r = (c >> 11 & 31) * 255 / 31; g = (c >> 5 & 63) * 255 / 63; b = (c & 31) * 255 / 31; return 0; }
bool second_picture(const std::string& bundles, const std::string& name, int& w, int& h, std::vector<u32>& px) {
  const Art* a = nullptr; for (auto& x : ART) if (name == x.name) a = &x; if (!a) return false; std::vector<u8> d; if (!part(bundles + "/" + a->file, a->at, a->size, d)) { rlog("second screen: picture %s could not be read", name.c_str()); return false; }
  w = a->w; h = a->h; px.assign((size_t)w * h, 0); int bw = (w + 3) / 4, bh = (h + 3) / 4, bs = a->fmt == 12 ? 16 : 8; if ((a->fmt != 12 && a->fmt != 10) || d.size() < (size_t)bw * bh * bs) return false;
  for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
    const u8* b = &d[(size_t)(by * bw + bx) * bs]; u8 al[8] = {255}; u64 ai = 0; if (bs == 16) { al[0] = b[0]; al[1] = b[1]; for (int i = 2; i < 8; i++) al[i] = al[0] > al[1] ? (u8)(((8 - i) * al[0] + (i - 1) * al[1]) / 7) : i < 6 ? (u8)(((6 - i) * al[0] + (i - 1) * al[1]) / 5) : i == 6 ? 0 : 255; memcpy(&ai, b + 2, 6); b += 8; }
    u32 c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8, ci; memcpy(&ci, b + 4, 4); int r[4], g[4], l[4]; rgb(c0, r[0], g[0], l[0]); rgb(c1, r[1], g[1], l[1]); bool four = bs == 16 || c0 > c1;
    for (int i = 2; i < 4; i++) { if (four) { int x = i - 1; r[i] = ((3 - x) * r[0] + x * r[1]) / 3; g[i] = ((3 - x) * g[0] + x * g[1]) / 3; l[i] = ((3 - x) * l[0] + x * l[1]) / 3; } else if (i == 2) { r[2] = (r[0] + r[1]) / 2; g[2] = (g[0] + g[1]) / 2; l[2] = (l[0] + l[1]) / 2; } else r[3] = g[3] = l[3] = 0; }
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { int i = y * 4 + x, X = bx * 4 + x, Y = h - 1 - (by * 4 + y); if (X >= w || Y < 0) continue; int c = ci >> 2 * i & 3; u32 A = bs == 16 ? al[ai >> 3 * i & 7] : !four && c == 3 ? 0 : 255; px[(size_t)Y * w + X] = A << 24 | (u32)r[c] << 16 | (u32)g[c] << 8 | (u32)l[c]; }
  }
  return true;
}
