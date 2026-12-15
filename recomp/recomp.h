#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
// Guest state block shared by translated code and the runtime (x28 in translated code).
#ifndef RF_CTX
struct Ctx {
  uint64_t gpr[16];      // 0x000
  uint8_t xmm[16][16];   // 0x080
  uint64_t teb;          // 0x180 gs base
  uint64_t hostSp;       // 0x188
  uint64_t imageBase;    // 0x190
  uint64_t codeBase;     // 0x198
  uint64_t table;        // 0x1A0 u32 code offset per image byte, 0 = not code
  uint64_t hostcall;     // 0x1A8 void(*)(Ctx*, uint32_t importIndex)
  uint64_t trap;         // 0x1B0 void(*)(Ctx*, uint64_t guestAddress)
  uint64_t segBase;      // 0x1B8 host sp just above the host frames of the running enter()
  uint64_t seg;          // 0x1C0 runtime's record of that enter()
  uint64_t stop;         // 0x1C8 polling builds: not 0 asks the thread to go to poll at its next backward jump, x17 = where to go on
  uint64_t poll;         // 0x1D0
  uint64_t hookOn;       // 0x1D8 u32 switch per Hook::id, 0 = off
};
#endif
struct Import { std::string dll, name; uint32_t thunkRva; };
struct Module { std::string path, name; uint32_t rva, size, entry, textLo, textHi, pdata, npdata, tls; bool tso; uint32_t plainLo, plainHi; std::map<std::string, uint32_t> exports; };
// Asks the runtime (hostcall index 0x10000 + id) before the instruction at rva, while its switch in Ctx::hookOn is set.
// The runtime may change guest registers and memory; the instruction then runs as usual.
struct Hook { uint32_t rva, id; };
struct Stats { size_t insns = 0, unhandled = 0, tables = 0, tableTargets = 0, kindConflicts = 0; std::map<std::string, int> missing; };
struct Recomp {
  static constexpr uint64_t BASE = 0x140000000ull;
  static constexpr uint32_t THUNKS = 0xf000000, NTHUNK = 0x10000, SPAN = 0x10000000;  // 256 MB window: modules, then 16 byte thunk cells
  std::vector<uint8_t> image;
  std::vector<Module> mods;
  std::vector<Hook> hooks;
  std::vector<Import> imports;
  std::vector<uint32_t> code;
  std::vector<std::pair<uint32_t, uint32_t>> map; // rva -> code byte offset
  std::vector<uint32_t> relocs, missRva;
  std::vector<size_t> relocEnd;  // per module end position in relocs
  uint32_t enterOff = 0, resumeOff = 0, stubEnd = 0;  // stubs sit below stubEnd
  int tsoLevel = 3; bool fast = true, poll = false;
  Stats st;
  bool load(const std::vector<std::string>& paths, std::string& err);
  void translate();  // all modules, in parallel
  void translateModule(size_t k, std::vector<uint32_t>& code, std::vector<std::pair<uint32_t, uint32_t>>& map, Stats& st, std::vector<uint32_t>& missRva);
  // Test hook: translate one instruction standalone. kind in/out: 0 integer flags, 1 fp-compare flags.
  bool single(const uint8_t* b, int n, uint32_t rva, uint32_t liveOut, std::vector<uint32_t>& out, int& kind, int& len, uint32_t& writes);
};
