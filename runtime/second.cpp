// Listens to the calls between the DS code (SanDLL) and the Unity game, to know what the second screen has to show.
// Every call is passed on unchanged.
#include "second.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
void rlog(const char* fmt, ...);
static std::mutex g_m; static Second S; static std::map<std::string, u64> g_orig, g_real; static bool g_log;
Second second_state() { std::lock_guard<std::mutex> l(g_m); return S; }
static void record(const std::string& k, const u64* a); static std::string quick(u64 now); std::string second_text(), second_objects();
// Test aid: SECLOG=<file> keeps the current state in that file
static void testDump() { { static std::string was; std::string t = second_text(), o; size_t p = 0; while (p < t.size()) { size_t e = t.find('\n', p); std::string l = t.substr(p, e - p); for (const char* k : {"scene ", "page ", "name ", "info ", "row ", "item "}) if (!l.compare(0, strlen(k), k)) o += l.substr(0, 60) + " | "; p = e + 1; } static std::mutex m; std::lock_guard<std::mutex> g(m); if (o != was) { was = o; rlog("STATE %llu %s", (unsigned long long)(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() % 1000000), o.c_str()); } } static std::atomic<u64> due{0}; u64 n = (u64)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); if (n < due) return; due = n + 300; std::string t = second_text() + second_objects(); if (FILE* f = fopen(getenv("SECLOG"), "wb")) { fwrite(t.data(), 1, t.size(), f); fclose(f); } }
static const std::map<std::string, int> HOOKS = {
  {"LoadSubScreen", 2}, {"LoadSubCharacter", 2}, {"LoadSubOBJ", 6}, {"FreeSubOBJ", 1}, {"SetSubCellNo", 2}, {"SetSubPosition", 3}, {"SetSubVisible", 2}, {"SetSubVisiblePlane", 1}, {"SetSubBG0Offset", 2}, {"SetSubBG1Offset", 2}, {"SetSubBG2Offset", 2}, {"SetSubBG3Offset", 2},
  {"UpdateText", 2}, {"UpdateTextPosition", 4}, {"AdsorbCursor", 5}, {"DeleteText", 1}, {"CreateSceneTask", 1}, {"DeleteSceneTask", 1}, {"PlayMovie", 1}, {"StopMovie", 0}, {"ShowStill", 2}, {"SetPlayerParam", 2}, {"SetPartyCharParam", 2}, {"SetStatusScreenParam", 1}, {"StartCreatingMap", 1},
  {"MapMiniCult", 3}, {"MapMiniCultFill", 1}, {"RandDungMapMiniCult", 5}, {"SetPartyNo", 4}, {"SetNameEntryInfo", 1}};
u64 second_proc(const char* n, u64 real) {
  if (!real || strncmp(n, "Set_", 4)) return real; std::string k = n + 4; auto h = HOOKS.find(k); if (h == HOOKS.end()) return real;
  static std::map<std::string, u64> made; std::lock_guard<std::mutex> l(g_m); g_log = getenv("SECLOG"); g_real[k] = real; if (made.count(k)) return made[k]; int cnt = h->second;
  u64 cb = thunk_new("second " + k, [k, cnt](Ctx* c) { u64 a[6]; for (int i = 0; i < 6; i++) a[i] = i < cnt ? getArg<u64>(c, i) : 0; record(k, a); if (g_log) testDump(); u64 o; { std::lock_guard<std::mutex> l(g_m); o = g_orig[k]; } c->gpr[0] = o ? guest_call(o, {a[0], a[1], a[2], a[3], a[4], a[5]}) : 0; });
  return made[k] = thunk_new("second set " + k, [k, cb](Ctx* c) { u64 r; { std::lock_guard<std::mutex> l(g_m); g_orig[k] = c->gpr[1]; r = g_real[k]; } rlog("second screen listens to %s", k.c_str()); c->gpr[0] = guest_call(r, {c->gpr[1] ? cb : 0}); });
}
static u64 millis() { return (u64)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// The level is in no callback. The DS code keeps the player at a fixed place, his numbers at +c0 and the level (from 0) in them; the instruction that reads it proves the version.
static int playerLevel() {
  auto i = g_real.find("SetPlayerParam"); if (i == g_real.end()) return 0; const u8* b = (const u8*)i->second - 0x18e410; static const u8 M[7] = {0x48, 0x8b, 0x3d, 0xb8, 0xf8, 0x2d, 0x00}; static const bool ok = !memcmp(b + 0x326b9, M, 7); if (!ok) return 0;
  const u8* p = *(const u8* const*)(b + 0x311f78); if (!p) return 0; const u8* q = *(const u8* const*)(p + 0xc0); return q ? *(const u16*)(q + 0xa8) + 1 : 0;
}
static void record(const std::string& k, const u64* a) {
  std::lock_guard<std::mutex> l(g_m); static std::map<std::string, std::string> last; char b[900]; b[0] = 0;
  if (k == "UpdateText") {
    const u8* t = (const u8*)a[1]; const char* s = *(const char* const*)(t + 8); int n = *(const int*)(t + 16); if (n < 0) n = 0; if (n > 600) n = 600; auto& x = S.text[a[0]]; x.s.assign(s ? s : "", s ? strnlen(s, n) : 0);
    x.x = *(const short*)(t + 22); x.y = *(const short*)(t + 24); x.flag = *(const u16*)(t + 26); x.color = t[28]; x.count = *(const u16*)(t + 20); snprintf(b, 900, "text %llx at %d,%d flag %x colour %d: %s", (unsigned long long)a[0], x.x, x.y, x.flag, x.color, x.s.c_str());
    x.seq = ++S.count;
  } else if (k == "UpdateTextPosition") { auto& x = S.text[a[0]]; x.x = (int)a[1]; x.y = (int)a[2]; x.hidden = !(a[3] & 255); }
  else if (k == "AdsorbCursor") { S.cursor[0] = (int)a[3]; S.cursor[1] = (int)a[4]; }
  else if (k == "DeleteText") S.text.erase(a[0]);
  else if (k == "LoadSubOBJ") { auto& o = S.obj[(u32)a[0]]; o.chr = (u32)a[1]; o.pic = (int)a[2]; o.cer = (int)a[4]; o.clr = (int)a[3]; o.faced = false; }
  else if (k == "FreeSubOBJ") S.obj.erase((u32)a[0]);
  else if (k == "SetSubCellNo") { auto& o = S.obj[(u32)a[0]]; o.cell = (int)a[1]; o.faced = true; }
  else if (k == "SetSubPosition") { auto& o = S.obj[(u32)a[0]]; o.x = (int)a[1]; o.y = (int)a[2]; o.placed = true; }
  else if (k == "SetSubVisible") { auto& o = S.obj[(u32)a[0]]; bool v = a[1] & 255; if (o.vis && !v) o.gone = millis(); o.vis = v; }
  else if (k == "LoadSubCharacter") S.pic[a[1] & 3] = (int)a[0];
  else if (k == "LoadSubScreen") { if ((a[1] & 255) < 4) S.screen[a[1] & 3] = (int)a[0]; }
  else if (k == "SetNameEntryInfo") S.typing = true;
  else if (k == "CreateSceneTask") { S.typing = false; if ((int)a[0] == 3) for (auto i = S.scenes.begin(); i != S.scenes.end();) i = i->first >= 5 && i->first != 30 ? S.scenes.erase(i) : std::next(i); S.scenes[(int)a[0]]++; int t = (int)a[0]; if (t == 3 || t == 7) S.page = 0; /* the menu (7) opens a moment before its page does: not the page of the load screen or the last menu */ if (t == 5 || t == 6 || t == 8 || t == 11 || t == 13 || t == 15 || t == 16 || (t >= 17 && t < 30)) S.page = t; }  // a new place: the load screen before it is gone
  else if (k == "DeleteSceneTask") { if ((int)a[0] == 4) S.typing = false; auto it = S.scenes.find((int)a[0]); if (it != S.scenes.end() && --it->second <= 0) S.scenes.erase(it); }
  else if (k == "StartCreatingMap") { S.map = (int)a[0]; S.maze.clear(); }
  else if (k == "PlayMovie") S.movie = true; else if (k == "StopMovie") S.movie = false; else if (k == "ShowStill") S.still = a[1] & 255;
  else if (k == "MapMiniCultFill") { for (auto& c : S.field) c = (u8)a[0]; } else if (k == "MapMiniCult") { int x = (short)a[0], y = (short)a[1]; if (x >= 0 && x < 32 && y >= 0 && y < 24) S.field[y * 32 + x] = (u8)a[2]; }
  else if (k == "RandDungMapMiniCult") { int x = (short)a[0], y = (short)a[1]; if (x >= 0 && x < 64 && y >= 0 && y < 64) { if (a[2] & 0xffff) S.maze[y * 64 + x] = (int)(a[2] & 0xffff); else S.maze.erase(y * 64 + x); } }
  else if (k == "SetPlayerParam" || k == "SetPartyCharParam") { const u32* p = (const u32*)a[1]; float f[2]; memcpy(f, p + 1, 8); if (k == "SetPlayerParam") { if (a[0] & 1) S.hp = f[0]; if (a[0] & 2) S.rp = f[1]; } snprintf(b, 900, "flag %llx id %x hp %.3f rp %.3f lv %d exp %u | %08x %08x %08x", (unsigned long long)a[0], p[0], f[0], f[1], (int)(p[3] & 65535), p[4], p[6], p[7], p[8]); }
  else if (k == "SetStatusScreenParam") { const u32* p = (const u32*)a[0]; float f[4]; memcpy(f, p, 16); snprintf(b, 900, "hp %.3f rp %.3f lv %d exp %.3f money %u type %08x", f[0], f[1], (int)(p[2] & 65535), f[3], p[4], *(const u32*)((const u8*)p + 34)); }
  if (S.scenes.count(3)) { static u64 due; u64 n = millis(); if (n >= due) { due = n + 250; S.level = playerLevel(); } }  // now and then, on the game's own thread
  if (!g_log) return; if (!b[0]) snprintf(b, 900, "%lld %lld %lld %lld %lld %lld", (long long)(i32)a[0], (long long)(i32)a[1], (long long)(i32)a[2], (long long)(i32)a[3], (long long)(i32)a[4], (long long)(i32)a[5]);
  std::string key = k + (k == "UpdateText" || k.find("OBJ") != k.npos || k.find("Cell") != k.npos || k.find("Visible") != k.npos || k.find("Position") != k.npos || k == "SetPlayerParam" || k == "SetPartyCharParam" ? std::to_string(a[0]) : ""); auto& o = last[key]; if (o != b || k.find("SceneTask") != k.npos) { o = b; rlog("SEC %s %s", k.c_str(), b); }
}

// ---- the state as text, one fact per line, for Deck.java
static const char* mapPic() {
  static const struct { int id; const char* n; } M[] = {{5264, "bg_map_11_city"}, {5300, "bg_map_f_room00"}, {5273, "bg_map_dungA"}, {5276, "bg_map_dungB"}, {5279, "bg_map_dungC"}, {5282, "bg_map_dungD"}, {5285, "bg_map_dungE"}, {5288, "bg_map_dungE_2"}, {5291, "bg_map_dungE_3"},
    {5303, "bg_map_room00"}, {5306, "bg_map_room01"}, {5309, "bg_map_room02"}, {5312, "bg_map_room03"}, {5315, "bg_map_room04"}, {5318, "bg_map_room05"}, {5321, "bg_map_room06"}, {5324, "bg_map_room07"}, {5327, "bg_map_room08"}, {5330, "bg_map_room09"}, {5333, "bg_map_room10"}, {5336, "bg_map_room11"}, {5339, "bg_map_room12"}};
  for (int i = 0; i < 4; i++) for (auto& m : M) if (S.pic[i] == m.id) return m.n; return "";
}
static const char* const ICONS[] = {
#include "second_icons.inc"
};
static std::string plain(const std::string& t) { std::string o; for (size_t i = 0; i < t.size(); i++) { u8 c = (u8)t[i]; if (c == '\n' || c == '\r') o += '\x01'; else if (c >= 0x20) o += (char)c; } return o; }
// What the cursor of a menu is on. The menus keep all their texts and move those of other pages out of the DS screen (192 high):
// flag c05 is a description, the name stands 28 above it with the picture 12 below that, flag 1 is the line of facts, flag 40 is a row of a list
static std::string selected() {
  char b[80]; snprintf(b, 80, "page %d\n", S.page); std::string o = b; const Second::Text *info = nullptr, *name = nullptr, *facts = nullptr, *row = nullptr, *have = nullptr, *then = nullptr;
  auto newer = [](const Second::Text* a, const Second::Text& t) { return !a || t.seq > a->seq; };
  for (auto& it : S.text) {
    auto& t = it.second; if (t.hidden || t.y < 0 || t.y >= 192 || t.s.empty()) continue;
    if (t.flag == 0xc05 && newer(info, t)) info = &t; else if (t.flag == 1 && newer(facts, t)) facts = &t; else if (t.flag == 0xc65 && t.x == 182 && newer(have, t)) have = &t; else if (t.flag == 0xc65 && t.x == 207 && newer(then, t)) then = &t;
    else if ((t.flag & 0xfff) == 0x40 && abs(t.y + 8 - S.cursor[1]) <= 7 && newer(row, t)) row = &t;
  }
  if (info) for (auto& it : S.text) { auto& t = it.second; if (!t.hidden && t.flag == 0xc45 && t.y == info->y - 28 && !t.s.empty() && newer(name, t)) name = &t; }
  if (have) o += "power " + plain(have->s) + "\n"; if (then && name) o += "then " + plain(then->s) + "\n";
  if (name) { o += "name " + plain(name->s) + "\n"; for (auto& it : S.obj) { auto& q = it.second; if (q.vis && q.pic >= 3532 && q.pic < 4420 && q.x == 12 && q.y == name->y + 12) { o += std::string("item ") + ICONS[q.pic - 3532] + "\n"; break; } } }
  else if (row && info) o += "row " + plain(row->s) + "\n";
  if (info) o += "info " + plain(info->s) + "\n"; if (name && facts) o += "facts " + plain(facts->s) + "\n"; return o;
}
std::string second_text() {
  std::lock_guard<std::mutex> l(g_m); std::string o; char b[400];
  int digit[20]; for (int& d : digit) d = -1; bool hud = false; int season = -1, sky = -1, week = -1;
  static const struct { int x, y; } P[16] = {{179, 173}, {186, 173}, {193, 173}, {200, 173}, {207, 173}, {214, 173}, {221, 173}, {228, 173}, {90, 185}, {98, 185}, {150, 185}, {158, 185}, {196, 185}, {204, 185}, {216, 185}, {224, 185}};
  for (auto& it : S.obj) {
    auto& q = it.second; if (!q.vis) continue;
    if (q.cer >= 5478 && q.cer <= 5484) season = (q.cer - 5478) / 2; else if (q.cer >= 5488 && q.cer <= 5508) sky = (q.cer - 5488) / 2; else if (q.cer == 5511) sky = 11; else if (q.cer >= 5454 && q.cer <= 5466) week = (q.cer - 5454) / 2;
    if (q.cer == 17 || q.cer == 21) for (int i = 0; i < 16; i++) if (abs(q.x - P[i].x) <= 1 && abs(q.y - P[i].y) <= 1) digit[i] = q.cell;
  }
  hud = digit[15] >= 0 || digit[13] >= 0; auto num = [&](int a, int n) { int v = 0; for (int i = a; i < a + n; i++) v = v * 10 + (digit[i] > 0 && digit[i] < 10 ? digit[i] : 0); return v; };
  auto in = [&](int n) { return S.scenes.count(n) != 0; }; int menu = -1; for (auto& n : S.scenes) if (n.first >= 5 && n.first != 30) menu = n.first;
  bool place = false, talk = false; for (auto& it : S.text) { auto& t = it.second; if (t.s.empty()) continue; if (t.x == 32 && t.y == 2) place = true; else if (t.x == 6 && t.y == 138) talk = true; }  // cutscenes take the place name away
  o = std::string("scene ") + (S.movie ? "movie" : in(1) ? "off" : menu >= 0 ? "menu" : !in(3) ? "off" : !hud || S.still || !place ? "event" : talk ? "talk" : "field") + "\n";
  if (S.typing) o += "typing 1\n"; if (!in(1) && menu >= 0) o += selected();
  if (hud) { snprintf(b, 400, "time %d %d %d %d %d\nweather %d %d\nmoney %d\n", num(8, 2), season, num(10, 2), num(12, 2), num(14, 2), sky, week, num(0, 8)); o += b; }
  snprintf(b, 400, "stat %d %d %d\npic %s\n", (int)(S.hp * 1000), (int)(S.rp * 1000), S.level, mapPic()); o += b;
  if (!*mapPic()) for (auto& t : S.maze) if (t.second <= 16) { snprintf(b, 400, "tile %d %d %d\n", t.second - 1, t.first % 64, t.first / 64); o += b; }  // the random dungeon's map is put together from pieces of 8 DS pixels
  u64 now = millis();  // the DS lets the faces blink; here they stay
  for (auto& it : S.obj) { auto& q = it.second; if ((q.vis || (q.gone && now - q.gone < 900)) && q.pic == 5540 && q.placed && q.faced) { snprintf(b, 400, "npc %d %d %d\n", q.cell, q.x, q.y); o += b; } }
  for (auto& it : S.text) { auto& t = it.second; std::string p = plain(t.s); if (p.empty()) continue; if (t.x == 32 && t.y == 2 && t.flag & 0x100) o += "place " + p + "\n"; else if (t.flag & 0x100) { snprintf(b, 400, "note %d %d ", t.x, t.y); o += b + p + "\n"; } }
  if (in(3) && menu < 0) o += quick(now);
  return o;
}
// The game's quick bar (L1): its icons stand in a row at y 176 while it is open, the name of the chosen one above them. Where the name starts tells the group: tools, abilities, items.
// The bar draws its pictures in the game itself, so the chosen one is copied from the finished frame once it stands still.
void gfx_grab(int x, int y, int w, int h, int id); bool gfx_grabbed(int id, std::vector<u32>& px, int& w, int& h);
static std::string quick(u64 now) {
  int row = 0; for (auto& it : S.obj) { auto& q = it.second; if (q.placed && q.y == 176 && q.x >= 120 && q.x <= 280) row++; }
  static std::string was; static int cat = -1, id = 0, asked = -1; static u64 since = 0;
  std::string name; int c = -1; for (auto& it : S.text) { auto& t = it.second; if (t.y == 148 && t.flag == 4 && !t.hidden && (t.x == 21 || t.x == 45 || t.x == 69)) { name = plain(t.s); c = (t.x - 21) / 24; } }
  if (row < 3 || name.empty()) { char b[64]; snprintf(b, 64, "quick closed %d %d\n", cat, id); return b; }
  static std::map<std::string, int> known; static int next = 0;  // each thing's picture is copied once, then shown again at once
  if (name != was || c != cat) { was = name; cat = c; since = now; std::string k = std::to_string(c) + name; auto f = known.find(k); if (f != known.end()) id = asked = f->second; else { id = ++next + 100000; known[k] = id; } }
  if (now - since > 150 && asked != id) { asked = id; gfx_grab(908, 956, 104, 104, id); }
  char b[64]; snprintf(b, 64, "quick open %d %d ", cat, id); return b + name + "\n";
}
// Test aid: every sprite and text of the bottom screen
std::string second_objects() {
  std::lock_guard<std::mutex> l(g_m); std::string o = "# scenes"; char b[200]; for (auto& n : S.scenes) o += " " + std::to_string(n.first) + "x" + std::to_string(n.second); o += "\n";
  for (auto& it : S.obj) { auto& q = it.second; snprintf(b, 200, "# obj %u pic %d cer %d cell %d at %d,%d %s\n", it.first, q.pic, q.cer, q.cell, q.x, q.y, q.vis ? "shown" : "hidden"); o += b; }
  for (auto& it : S.text) { auto& t = it.second; snprintf(b, 60, "# text %d,%d flag %x: ", t.x, t.y, t.flag); o += b + plain(t.s).substr(0, 60) + " #" + std::to_string(t.seq) + (t.hidden ? " hidden" : "") + " hex "; for (u8 c : t.s.substr(0, 160)) { snprintf(b, 60, c >= 32 && c < 127 ? "%c" : "<%02x>", c); o += b; } o += "\n"; } snprintf(b, 60, "# cursor %d,%d\n", S.cursor[0], S.cursor[1]); return o + b;
}
bool second_typing() { std::lock_guard<std::mutex> l(g_m); return S.typing; }
