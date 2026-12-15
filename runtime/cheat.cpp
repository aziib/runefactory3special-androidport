// Cheats for the start screen and the Android Back menu. They work at the same places of the game as FLiNG's "Plus 22" PC trainer
// (read from the trainer's file, never run): a few spots in the translated code ask here first (Recomp::hooks), only while their
// cheat is on. A spot is left out when the program at that address is not the expected one (another version of the game).
#include "rt.h"
#include "../recomp/recomp.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
enum {  // the numbers Cheats.java uses
  GOD, HP, RP, ALLY_HP, POT, AUTOWATER, GROW, GAME_SPEED, ONE_HIT, DAMAGE, DEFENSE, EXP_MAX, EXP, SKILL_MAX, SKILL, FRIEND_MAX, FRIEND, FREEZE, DAY_SPEED,
  GOLD, LUMBER, ITEM, COUNT
};
static const int PERCENT = 1 << GAME_SPEED | 1 << DAMAGE | 1 << DEFENSE | 1 << EXP | 1 << SKILL | 1 << FRIEND | 1 << DAY_SPEED;  // 100 = unchanged
static std::atomic<int> g_val[COUNT], g_itemEdit;
static bool init = [] { for (int i = 0; i < COUNT; i++) g_val[i] = PERCENT >> i & 1 ? 100 : 0; return true; }();

// ---- spots in the program: module, address in it, the bytes that must be there
enum { H_PLAYER, H_GOD, H_POT, H_AUTOWATER, H_GROW, H_GROW2, H_SPEED, H_ALLY, H_DMG, H_ITEM, H_EXP, H_SKILL, H_FRIEND, H_DAY, H_COUNT };
struct Spot { const char* mod; u32 rva; const char* bytes; int n; };
static const Spot SPOTS[H_COUNT] = {
  {"sandll.dll", 0x85664, "\x48\x8b\x80\xc0\x00\x00\x00", 7},      // rax = a character (the player when the cheat is meant for it), its values at +0xc0
  {"sandll.dll", 0x5adaf, "\xa8\x20\x0f\x85", 4},                  // test al,20h: set = the attack misses the character rbx
  {"sandll.dll", 0x86445, "\x0f\xb6\xbb\x0f\x05\x00\x00", 7},      // edi = water left in the can at rbx+50fh (full at +510h)
  {"sandll.dll", 0x1146a8, "\x48\x83\xc3\x08", 4},                 // morning: the field square at rbx was just made dry
  {"sandll.dll", 0x1168f8, "\x8b\x17\x8b\xc2", 4},                 // edx = a field square at rdi
  {"sandll.dll", 0xd2ccb, "\x8b\x10\xd1\xea", 4},                  // edx = a field square at rax
  {"unityplayer.dll", 0x8c05e3, "\xf3\x0f\x10\x98\xfc\x00\x00\x00", 8},  // Unity's time scale at rax+0fch
  {"sandll.dll", 0x7df3a, "\x48\x8b\x86\xc0\x00\x00\x00", 7},      // rsi = a companion
  {"sandll.dll", 0x5b571, "\x8b\x4b\x04\x8b\xf0", 5},              // eax = damage that the character rbx takes
  {"sandll.dll", 0x1a21d, "\x8b\x08\xf7\xc1\x00\x3c\x00\x00", 8},  // rax = the item the cursor is on, amount in bits 10..13
  {"sandll.dll", 0x62c89, "\x41\x03\xc8\x41\x3b\xcb", 6},          // ecx = experience, r8d = experience gained
  {"sandll.dll", 0x63b17, "\x41\x03\xc8\x3b\xcd", 5},              // ecx = skill experience, r8d = gained
  {"sandll.dll", 0x16f7cb, "\x44\x8b\xca\x4d\x85\xdb", 6},         // edx = friendship gained with a villager
  {"sandll.dll", 0x128acd, "\x41\x01\x06", 3},                     // eax = time of day that passes now
};
alignas(64) static u32 g_on[64];  // read by translated code: one switch per spot
static u32 g_found;
static std::atomic<u64> g_san;  // where SanDLL is
static std::atomic<bool> g_speedBack;  // time scale has to go back to 1 once

static void update() {
  auto v = [](int i) { return g_val[i].load(); };
  bool dmg = v(ONE_HIT) || v(DAMAGE) != 100 || v(DEFENSE) != 100;
  u32 on[H_COUNT] = {};
  on[H_PLAYER] = v(HP) || v(RP);
  on[H_GOD] = v(GOD);
  on[H_POT] = v(POT);
  on[H_AUTOWATER] = v(AUTOWATER);
  on[H_GROW] = on[H_GROW2] = v(GROW);
  on[H_SPEED] = v(GAME_SPEED) != 100 || g_speedBack;
  on[H_ALLY] = v(ALLY_HP) || dmg;
  on[H_DMG] = dmg;
  on[H_ITEM] = 1;  // remembers the item for the Back menu
  on[H_EXP] = v(EXP_MAX) || v(EXP) != 100;
  on[H_SKILL] = v(SKILL_MAX) || v(SKILL) != 100;
  on[H_FRIEND] = v(FRIEND_MAX) || v(FRIEND) != 100;
  on[H_DAY] = v(FREEZE) || v(DAY_SPEED) != 100;
  for (int i = 0; i < H_COUNT; i++) ((volatile u32*)g_on)[i] = g_found >> i & 1 ? on[i] : 0;
}
u32* cheat_flags() { return g_on; }

static bool findSpot(int i, const u8* code) { const Spot& s = SPOTS[i]; return !memcmp(code, s.bytes, s.n); }
void cheat_hooks(Recomp& r) {  // before the translation
  for (int i = 0; i < H_COUNT; i++)
    for (auto& m : r.mods) if (m.name == SPOTS[i].mod) {
      u32 a = m.rva + SPOTS[i].rva;
      if (a + SPOTS[i].n <= r.image.size() && findSpot(i, &r.image[a])) { r.hooks.push_back({a, (u32)i}); g_found |= 1u << i; }
      else rlog("cheats: spot %s+%x is different in this version of the game", SPOTS[i].mod, SPOTS[i].rva);
    }
  update();
}
void cheat_module(const std::string& name, u64 base) { if (name == "sandll.dll") g_san = base; }
// PC test host, where the game runs natively: the spots of a module that just loaded, {address, number}
std::vector<std::pair<u64, u32>> cheat_native(const std::string& name, u64 base) {
  std::vector<std::pair<u64, u32>> o; cheat_module(name, base);
  for (int i = 0; i < H_COUNT; i++) if (name == SPOTS[i].mod) { if (findSpot(i, (const u8*)base + SPOTS[i].rva)) { o.push_back({base + SPOTS[i].rva, (u32)i}); g_found |= 1u << i; } else rlog("cheats: spot %s+%x is different", SPOTS[i].mod, SPOTS[i].rva); }
  update(); return o;
}

// ---- the player and its values
template <class T> static T& at(u64 a) { return *(T*)a; }
static u64 ptr(u64 a) { u64 p = a ? at<u64>(a) : 0; return p >= 0x10000 && !(p & 7) && p < (1ull << 48) ? p : 0; }
static u64 player() {  // the character SanDLL+85600 shows the values of
  u64 s = g_san; if (!s) return 0; if (u64 p = ptr(s + 0x311f78)) return p; if (u64 p = ptr(s + 0x311f80)) return p; return ptr(s + 0x311f88);
}
static u64 stats(u64 chr) { return chr ? ptr(chr + 0xc0) : 0; }
static std::atomic<u64> g_allies[4], g_item;
static std::atomic<int> g_allyAge;
static bool ours(u64 chr) {  // the player or a companion
  if (!chr) return false; if (chr == player()) return true;
  for (auto& a : g_allies) if (a == chr) return true; return false;
}
static u32 scale(u32 v, int pct) { return (u32)std::min<int64_t>(0xffffffffll, (int64_t)v * pct / 100); }
static void set32(Ctx* c, int r, u32 v) { c->gpr[r] = v; }
static u32 lo32(Ctx* c, int r) { return (u32)c->gpr[r]; }
static void grow(u64 a) {  // a planted crop that has not grown yet: ripe (the trainer's rule)
  if (!a) return; u32 w = at<u32>(a);
  if (!(w >> 24 & 15) || !(w >> 1 & 127) || (w >> 12 & 15) >= 5) return;
  at<u32>(a) = (w & 0xffff0fff) | 0x5000;
}
// HP (which 0) or RP (1) up to the maximum, which sits at +8 (HP low, RP high, whole numbers). The trainer writes 99999 instead,
// which a save would keep.
static void full(u64 s, int which) { u32 m = at<u32>(s + 8) >> 16 * which & 0xffff; if (m && at<u32>(s + 4 * which) < m << 12) at<u32>(s + 4 * which) = m << 12; }
enum { RAX_ = 0, RCX_ = 1, RDX_ = 2, RBX_ = 3, RSI_ = 6, RDI_ = 7, R8_ = 8, R14_ = 14 };
void cheat_hook(Ctx* c, u32 id) {
  static std::atomic<int> seen[H_COUNT]; if (id < H_COUNT && !seen[id]++) rlog("cheats: spot %u reached", id);
  switch (id) {
  case H_PLAYER: {
    u64 s = stats(c->gpr[RAX_]); if (!s || c->gpr[RAX_] != player()) break;
    if (g_val[HP]) full(s, 0);
    if (g_val[RP]) full(s, 1);
    break;
  }
  case H_GOD: { u64 p = player(); if (p && c->gpr[RDX_] == stats(p)) c->gpr[RAX_] |= 0x20; break; }
  case H_POT: { u64 b = c->gpr[RBX_]; if (b) at<u8>(b + 0x50f) = at<u8>(b + 0x510); break; }
  case H_AUTOWATER: if (u64 b = c->gpr[RBX_]) at<u32>(b) |= 0x10000000; break;
  case H_GROW: grow(c->gpr[RDI_]); break;
  case H_GROW2: grow(c->gpr[RAX_]); break;
  case H_SPEED: {
    u64 t = c->gpr[RAX_]; if (!t) break; float& f = at<float>(t + 0xfc); if (!(f > 0)) break;
    int v = g_val[GAME_SPEED]; if (v != 100) { static bool once; if (!once) { once = true; rlog("cheats: time scale %.2f -> %.2f", f, v / 100.f); } f = v / 100.f; } else if (g_speedBack.exchange(false)) { f = 1; update(); }
    break;
  }
  case H_ALLY: {
    u64 a = c->gpr[RSI_];
    if (++g_allyAge > 10000) { g_allyAge = 0; for (auto& x : g_allies) x = 0; }
    bool known = false; for (auto& x : g_allies) known |= x == a;
    if (!known) { for (int i = 3; i > 0; i--) g_allies[i] = g_allies[i - 1].load(); g_allies[0] = a; }
    if (g_val[ALLY_HP]) if (u64 s = stats(a)) full(s, 0);
    break;
  }
  case H_DMG: {
    u32 d = lo32(c, RAX_);
    if (ours(c->gpr[RBX_])) { int k = g_val[DEFENSE]; if (k != 100 && k > 0) d = (u32)((u64)d * 100 / k); }
    else { if (g_val[DAMAGE] != 100) d = scale(d, g_val[DAMAGE]); if (g_val[ONE_HIT]) d = 0x0270f000; }
    set32(c, RAX_, d);
    break;
  }
  case H_ITEM: {
    u64 a = c->gpr[RAX_]; g_item = a; if (!a) break;
    int n = g_itemEdit.exchange(0); u32 w = at<u32>(a);
    if (n > 0 && (w & 0x3c00)) at<u32>(a) = (w & 0xffffc3ff) | (u32)std::min(n, 9) << 10;
    break;
  }
  case H_EXP: case H_SKILL: {
    int k = g_val[id == H_EXP ? EXP : SKILL]; if (k != 100) c->gpr[R8_] = scale(lo32(c, R8_), k);
    if (g_val[id == H_EXP ? EXP_MAX : SKILL_MAX]) set32(c, RCX_, id == H_EXP ? 999999999 : 9999999);
    break;
  }
  case H_FRIEND: {
    int k = g_val[FRIEND]; if (k != 100 && (int)lo32(c, RDX_) > 0) set32(c, RDX_, scale(lo32(c, RDX_), k));
    if (g_val[FRIEND_MAX]) set32(c, RDX_, 9999999);
    break;
  }
  case H_DAY: {
    if (g_val[FREEZE]) set32(c, RAX_, 0); else if (g_val[DAY_SPEED] != 100) set32(c, RAX_, scale(lo32(c, RAX_), g_val[DAY_SPEED]));
    break;
  }
  }
}

// ---- the menus: switches, and values of the loaded game (-1 = there is no loaded game / no item)
void cheat_set(int id, int v) {
  if (id < 0 || id >= COUNT) return;
  if (id == GOLD || id == LUMBER) {
    u64 s = stats(player()); if (!s) return;
    if (id == GOLD) at<u32>(s + 0xbc) = (u32)std::max(0, std::min(v, 999999999)); else at<u16>(s + 0xc0) = (u16)std::max(0, std::min(v, 65535));
    return;
  }
  if (id == ITEM) { g_itemEdit = std::max(1, std::min(v, 9)); return; }
  if (id == GAME_SPEED && v == 100 && g_val[id] != 100) g_speedBack = true;
  g_val[id] = v; update();
  rlog("cheat %d = %d", id, v);
}
int cheat_get(int id) {
  if (id < 0 || id >= COUNT) return 0;
  if (id == GOLD || id == LUMBER) { u64 s = stats(player()); return !s ? -1 : id == GOLD ? (int)at<u32>(s + 0xbc) : at<u16>(s + 0xc0); }
  if (id == ITEM) { int e = g_itemEdit; if (e) return e; u64 a = g_item; if (!a) return -1; u32 w = at<u32>(a); return w & 0x3c00 ? (int)(w >> 10 & 15) : -1; }
  return g_val[id];
}
void cheat_start(const char* s) {  // "number:value,number:value" from the start screen
  while (s && *s) { int id = atoi(s); const char* c = strchr(s, ':'); if (!c) break; cheat_set(id, atoi(c + 1)); s = strchr(c, ','); if (s) s++; }
}
std::string cheat_dump() {  // PC tests: the player's first values
  u64 s = stats(player()); if (!s) return "no player"; std::string o; char b[20];
  for (int i = 0; i < 16; i++) { snprintf(b, 20, "%x ", at<u32>(s + 4 * i)); o += b; } return o;
}
