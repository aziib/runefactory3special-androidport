#include "sub2d.h"
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <algorithm>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
static u16 r16(const u8* p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 r32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }
#define M4(a, b, c, d) (u32(a) | u32(b) << 8 | u32(c) << 16 | u32(d) << 24)
void Sub2D::open(const u8* d, size_t len) { arc = d; arcLen = len; n = len > 12 ? r32(d + 8) : 0; if (12 + 8ull * n > len) n = 0; }
// The DS code shares tile and palette memory between planes; the archive keeps tiles, colours and map of one picture next to
// each other, so a map takes the closest tiles and colours loaded before it.
void Sub2D::loadChar(int id, int bg) { bgChar[bg & 3] = id; if (!(bg & 3)) bare = true; for (int i = 3; i; i--) chars[i] = chars[i - 1]; chars[0] = id; }
void Sub2D::loadPal(int id) { bgPal = id; hasBgPal = false; for (int i = 3; i; i--) pals[i] = pals[i - 1]; pals[0] = id; }
void Sub2D::loadScreen(int id, int bg) {
  bg &= 3; bgScr[bg] = id; if (!bg) bare = false; auto best = [&](const int* l, int def) { int r = def, d = 8; for (int i = 0; i < 4; i++) if (l[i] && abs(l[i] - id) < d) d = abs(l[i] - id), r = l[i]; return r; };
  scrChar[bg] = best(chars, bgChar[bg]); scrPal[bg] = best(pals, bgPal);
}
void Sub2D::mode() { for (int i = 0; i < 4; i++) bgScr[i] = 0; hasCult = false; }
bool Sub2D::file(int id, const u8*& p, u32& len) const {
  if (id < 1 || u32(id) > n) return false;
  const u8* e = arc + 12 + 8 * (id - 1); size_t o = 12 + 8ull * n + r32(e); len = r32(e + 4); if (o + len > arcLen) return false; p = arc + o; return true;
}
const u8* Sub2D::sect(int id, u32 magic, u32& len) const {
  const u8* p; u32 l; if (!file(id, p, l) || l < 24 || (p[4] != 0xff && p[4] != 0xfe)) return nullptr;
  for (u32 o = 16; o + 8 <= l;) { u32 s = r32(p + o + 4); if (r32(p + o) == magic) { len = std::min(s, l - o); return p + o; } if (s < 8) break; o += s; }
  return nullptr;
}
int Sub2D::cellOf(const Obj& o) const {
  u32 l; const u8* k = o.anim ? sect(o.anr, M4('K', 'N', 'B', 'A'), l) : nullptr; if (!k || l < 32) return o.cell;
  const u8 *b = k + 8, *s = b + r32(b + 4), *f = b + r32(b + 8), *a = b + r32(b + 12); if (o.seq >= r16(b)) return o.cell;
  s += 16 * o.seq; int cnt = r16(s), tot = 0; f += r32(s + 12); if (!cnt || f + 8 * cnt > k + l) return o.cell;
  for (int i = 0; i < cnt; i++) tot += r16(f + 8 * i + 4);
  float t = o.time; u32 mode = r32(s + 8); if (tot > 0 && (mode == 2 || mode == 4)) t = fmodf(t, (float)tot);
  int i = 0; for (; i < cnt - 1; i++) { float d = r16(f + 8 * i + 4); if (t < d) break; t -= d; }
  const u8* q = a + r32(f + 8 * i); return q + 2 <= k + l ? r16(q) : o.cell;
}
static u32 col(u16 c) { u32 r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31; return 0xff000000 | (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16; }
void Sub2D::render(u32* out) const {
  static const int W[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}}, H[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
  const u8* pd = nullptr; u32 pl = 0; auto pal = [&](int id, u32& cnt) -> const u8* { u32 l; const u8* s = sect(id, M4('T', 'T', 'L', 'P'), l); if (!s || l < 24) { cnt = 0; return nullptr; } cnt = (l - 24) / 2; return s + 24; };
  pd = pal(bgPal, pl);
  auto bgc = [&](u32 i) { return hasBgPal && i < 256 ? col(bgPalData[i]) : i < pl ? col(r16(pd + 2 * i)) : 0xff000000; };
  for (int i = 0; i < 256 * 192; i++) out[i] = bgc(0);
  auto drawObj = [&](const Obj& o, int cell, int prio, const Oam* m) {
    u32 cl, gl, pn; const u8 *c = sect(o.cer, M4('K', 'B', 'E', 'C'), cl), *g = sect(o.cgr, M4('R', 'A', 'H', 'C'), gl); if (!c || !g) return;
    const u8* p = pal(o.clr, pn); int nc = r16(c + 8), ext = r16(c + 10) == 1 ? 16 : 8; if (cell < 0 || cell >= nc) return;
    const u8 *cd = c + 8 + r32(c + 12), *q = cd + cell * ext, *od = cd + nc * ext; int cnt = r16(q); od += r32(q + 4);
    u32 map = r32(g + 16), bpp = r32(g + 12); int shift = map == 0x10 ? 0 : map == 0x100010 ? 1 : map == 0x200010 ? 2 : map == 0x300010 ? 3 : 0; int gw = r16(g + 10);
    const u8* px = g + 8 + r32(g + 28); u32 plen = r32(g + 24); if (px + plen > g + gl) plen = u32(g + gl - px);
    bool two = map == 0 && gw != 0xffff, bmp = r32(g + 20) & 1; (void)bpp;
    for (int i = cnt - 1; i >= 0; i--) {
      const u8* a = od + 6 * i; if (a + 6 > c + cl) continue; u16 a0 = r16(a), a1 = r16(a + 2), a2 = r16(a + 4);
      if (!(a0 & 0x100) && (a0 & 0x200)) continue; if ((a2 >> 10 & 3) != prio && !m) continue;
      int sh = a0 >> 14, sz = a1 >> 14; if (sh > 2) continue; int w = W[sh][sz], h = H[sh][sz], y = (int8_t)(a0 & 255), x = (a1 & 511) >= 256 ? (a1 & 511) - 512 : a1 & 511;
      bool b8 = a0 & 0x2000, hf = a1 & 0x1000, vf = a1 & 0x2000; if (a0 & 0x100) hf = vf = false; if ((a0 & 0x300) == 0x300) x += w / 2, y += h / 2;
      u32 tile = a2 & 1023, pb = (a2 >> 12) * 16; u32 base = (tile << shift) * 32;
      for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) {
        int X = o.x + x + xx, Y = o.y + y + yy; if (X < 0 || Y < 0 || X >= 256 || Y >= 192) continue;
        int sx = hf ? w - 1 - xx : xx, sy = vf ? h - 1 - yy : yy; u32 at; int v;
        u32 tn = two ? (sy / 8) * gw + sx / 8 : (sy / 8) * (w / 8) + sx / 8;
        if (bmp) at = b8 ? base + sy * w + sx : base + (sy * w + sx) / 2; else at = b8 ? base + tn * 64 + (sy & 7) * 8 + (sx & 7) : base + tn * 32 + (sy & 7) * 4 + (sx & 7) / 2;
        if (at >= plen) continue; v = px[at]; if (!b8) { v = sx & 1 ? v >> 4 : v & 15; } if (!v) continue; if (!b8) v += pb;
        out[Y * 256 + X] = u32(v) < pn && p ? col(r16(p + 2 * v)) : hasObjPal ? col(objPal[v & 255]) : 0xffff00ff;
      }
    }
  };
  std::vector<const Obj*> l; for (auto& o : obj) if (o.second.vis) l.push_back(&o.second);
  std::stable_sort(l.begin(), l.end(), [](const Obj* a, const Obj* b) { return a->order > b->order; });
  for (int pr = 3; pr >= 0; pr--) {
    for (int b = 3; b >= 0; b--) if (bgPrio[b] == pr && (plane >> b & 1)) {
      u32 sl, gl; const u8 *s = sect(bgScr[b], M4('N', 'R', 'C', 'S'), sl), *g = sect(scrChar[b], M4('R', 'A', 'H', 'C'), gl); if (!s || !g) continue;
      u32 sp; const u8* sd = pal(scrPal[b], sp); auto bc = [&](u32 i) { return hasBgPal || !sd ? bgc(i) : i < sp ? col(r16(sd + 2 * i)) : 0xff000000; };
      int tw = r16(s + 8) / 8, th = r16(s + 10) / 8; if (!tw || !th) continue; bool b8 = r32(g + 12) == 4; const u8* px = g + 8 + r32(g + 28); u32 plen = u32(g + gl - px);
      for (int Y = 0; Y < 192; Y++) for (int X = 0; X < 256; X++) {
        int x = X + bgX[b], y = Y + bgY[b]; x = ((x % (tw * 8)) + tw * 8) % (tw * 8); y = ((y % (th * 8)) + th * 8) % (th * 8);
        int tx = x / 8, ty = y / 8; u32 mi = tw == 64 ? (tx / 32) * 1024 + ty * 32 + tx % 32 : ty * tw + tx; if (20 + 2 * mi + 2 > sl) continue;
        u16 e = r16(s + 20 + 2 * mi); int sx = e & 0x400 ? 7 - x % 8 : x % 8, sy = e & 0x800 ? 7 - y % 8 : y % 8; u32 t = e & 1023, at = b8 ? t * 64 + sy * 8 + sx : t * 32 + sy * 4 + sx / 2; if (at >= plen) continue;
        int v = px[at]; if (!b8) v = sx & 1 ? v >> 4 : v & 15; if (v) out[Y * 256 + X] = bc(b8 ? v : (e >> 12) * 16 + v);
      }
    }
    if (plane & 16) for (auto* o : l) drawObj(*o, cellOf(*o), pr, nullptr);
  }
  if (bright != 0) for (int i = 0; i < 256 * 192; i++) { u32 c = out[i], r = 0xff000000; float k = std::min(std::fabs(bright), 1.f); for (int s = 0; s < 24; s += 8) { float v = float(c >> s & 255); v = bright < 0 ? v * (1 - k) : v + (255 - v) * k; r |= u32(v) << s; } out[i] = r; }
}
