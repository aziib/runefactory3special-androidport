// The DS bottom screen, rebuilt from the calls of the DS code: 4 BG planes and the OBJ cells, 256x192.
#pragma once
#include <cstdint>
#include <map>
#include <vector>
#include <functional>
struct Sub2D {
  struct Obj { uint32_t chr = 0; int cgr = 0, clr = 0, cer = 0, anr = 0, cell = 0, x = 0, y = 0, seq = 0; float time = 0; bool vis = false, anim = false; uint32_t order = 0; };
  struct Oam { uint32_t task; uint16_t cell, a0, a1, a2; };
  const uint8_t* arc = nullptr; size_t arcLen = 0; uint32_t n = 0;
  int bgChar[4]{}, bgScr[4]{}, scrChar[4]{}, scrPal[4]{}, bgPal = 0, pals[4]{}, chars[4]{}, bgPrio[4]{0, 1, 2, 3}, bgX[4]{}, bgY[4]{}, plane = 0; float bright = 0;
  std::map<uint32_t, Obj> obj; std::vector<Oam> oam; uint32_t seqNo = 0;
  bool hasObjPal = false, hasBgPal = false; uint16_t objPal[256]{}, bgPalData[256]{};
  uint8_t cult[32 * 24]{}; bool hasCult = false, bare = false;                // small field squares of the map, set one by one
  void loadChar(int id, int bg); void loadPal(int id); void loadScreen(int id, int bg); void mode();
  void open(const uint8_t* d, size_t len);
  bool file(int id, const uint8_t*& p, uint32_t& len) const;   // ids as the DS code passes them (1 based)
  const uint8_t* sect(int id, uint32_t magic, uint32_t& len) const;
  int cellOf(const Obj& o) const;
  void render(uint32_t* out) const;                             // RGBA, 256x192
};
