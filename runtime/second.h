// State of the game as seen by the second screen.
#pragma once
#include "rt.h"
#include <map>
#include <set>
#include <string>
struct Second {
  struct Text { std::string s; int x = 0, y = 0, flag = 0, color = 0, count = 0; u32 seq = 0; bool hidden = false; };
  struct Obj { u32 chr = 0; int pic = 0, clr = 0, cer = 0, cell = 0, x = 0, y = 0; bool vis = true, placed = false, faced = false; u64 gone = 0; /* when it was hidden */ };
  std::map<u64, Text> text; std::map<u32, Obj> obj; std::map<int, int> scenes; int screen[4]{}, pic[4]{}, map = -1; bool typing = false, movie = false, still = false; float hp = 1, rp = 1; int level = 0; u32 count = 0; int cursor[2]{}, page = 0; u8 field[32 * 24]{}; std::map<int, int> maze;
};
Second second_state();
u64 second_proc(const char* name, u64 real);  // wraps the DS code's "Set_..." functions that install callbacks
std::string second_text();
// A picture of the second screen from the game's own files, as ARGB; false when there is none by that name
bool second_picture(const std::string& bundles, const std::string& name, int& w, int& h, std::vector<u32>& px);
bool second_typing();  // the game asks for a name
