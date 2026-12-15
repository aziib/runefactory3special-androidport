// Command line front end, and the C interface used by the PC test scripts.
#include "recomp.h"
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#define EX extern "C" __declspec(dllexport)
#else
#define EX extern "C"
#endif
static Recomp* g;
EX int rc_single(const uint8_t* b, int n, uint32_t rva, uint32_t live, uint32_t* out, int cap, int* kind, int* len, uint32_t* writes) {
  Recomp r;
  std::vector<uint32_t> o;
  if (!r.single(b, n, rva, live, o, *kind, *len, *writes)) return -1;
  if ((int)o.size() > cap) return -2;
  if (!o.empty()) memcpy(out, o.data(), o.size() * 4);
  return (int)o.size();
}
EX int rc_load(const char* list) {  // paths separated by |
  delete g;
  g = new Recomp;
  std::string e;
  std::vector<std::string> p; std::string l = list;
  for (size_t i = 0; i <= l.size();) { size_t e = l.find('|', i); if (e == std::string::npos) e = l.size(); p.push_back(l.substr(i, e - i)); i = e + 1; }
  if (!g->load(p, e)) { fprintf(stderr, "%s\n", e.c_str()); return 0; }
  g->translate();
  return 1;
}
EX uint32_t rc_info(int k) {
  switch (k) {
    case 0: return (uint32_t)g->code.size() * 4;
    case 1: return (uint32_t)g->map.size();
    case 2: return (uint32_t)g->imports.size();
    case 3: return g->enterOff;
    case 4: return (uint32_t)g->missRva.size();
    case 5: return g->mods[0].entry;
  }
  return 0;
}
EX const void* rc_ptr(int k) {
  switch (k) {
    case 0: return g->code.data();
    case 1: return g->map.data();
    case 2: return g->image.data();
    case 3: return g->missRva.data();
  }
  return nullptr;
}
EX const char* rc_import(int i) { static std::string s; s = g->imports[i].dll + "!" + g->imports[i].name; return s.c_str(); }
EX void rc_report() {
  auto& s = g->st;
  printf("instructions %zu, ARM64 code %zu bytes, jump tables %zu (%zu targets), flag conflicts %zu, untranslated %zu\n", s.insns, g->code.size() * 4, s.tables, s.tableTargets, s.kindConflicts, s.unhandled);
  for (auto& m : s.missing) printf("  %s %d\n", m.first.c_str(), m.second);
  fflush(stdout);
}
int main(int c, char** v) {
  if (c < 2 || !rc_load(v[1])) return 1;
  rc_report();
  for (size_t i = 0; i < g->missRva.size() && i < 60; i++) printf("%x ", g->missRva[i]);
  return 0;
}
