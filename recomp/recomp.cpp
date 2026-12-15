// PE loading, code discovery, flag analysis and whole-program emission.
#include "recomp.h"
#include "emit.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
static bool isCall(const Insn& x) { return x.i.mnemonic == ZYDIS_MNEMONIC_CALL; }
static bool isJcc(const Insn& x) { return x.i.meta.category == ZYDIS_CATEGORY_COND_BR; }
static bool isTerm(const Insn& x) {
  auto m = x.i.mnemonic;
  return m == ZYDIS_MNEMONIC_JMP || m == ZYDIS_MNEMONIC_RET || m == ZYDIS_MNEMONIC_INT3 || m == ZYDIS_MNEMONIC_INT || m == ZYDIS_MNEMONIC_UD2 || m == ZYDIS_MNEMONIC_HLT;
}
template <class T> static T rdv(const std::vector<uint8_t>& v, size_t o) { T t{}; if (o + sizeof(T) <= v.size()) memcpy(&t, &v[o], sizeof(T)); return t; }
typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

bool Recomp::single(const uint8_t* b, int n, u32 rva, u32 liveOut, std::vector<u32>& out, int& kind, int& len, u32& writes) {
  Insn x;
  if (!decode(b, n, x)) return false;
  len = x.i.length;
  u32 rd, k;
  flagsOf(x, rd, writes, k);
  if (isTerm(x) || isCall(x) || isJcc(x)) return false;
  Asm A;
  int ko = KInt;
  if (!emitOne(A, x, rva, liveOut, kind, ko)) return false;
  kind = ko;
  out = A.c;
  return true;
}

bool Recomp::load(const std::vector<std::string>& paths, std::string& err) {
  image.assign(SPAN, 0);
  u32 at = 0;
  std::map<std::string, u32> exports;
  std::map<std::string, int> impIdx;
  std::vector<std::vector<uint8_t>> files;
  for (auto& p : paths) {
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) { err = "cannot open " + p; return false; }
    std::vector<uint8_t> d;
    fseek(f, 0, SEEK_END); d.resize(ftell(f)); fseek(f, 0, SEEK_SET);
    size_t got = fread(d.data(), 1, d.size(), f);
    fclose(f);
    if (got != d.size() || d.size() < 0x400 || d[0] != 'M' || d[1] != 'Z') { err = "not a PE file: " + p; return false; }
    u32 pe = rdv<u32>(d, 0x3c);
    if (rdv<u32>(d, pe) != 0x4550 || rdv<u16>(d, pe + 4) != 0x8664) { err = "not an x64 PE: " + p; return false; }
    u32 opt = pe + 24, ns = rdv<u16>(d, pe + 6), so = opt + rdv<u16>(d, pe + 20);
    Module m{};
    m.path = p; m.rva = at; m.size = rdv<u32>(d, opt + 56); m.entry = at + rdv<u32>(d, opt + 16);
    if ((u64)at + m.size > THUNKS) { err = "modules too large"; return false; }
    memcpy(&image[at], d.data(), std::min<size_t>(rdv<u32>(d, opt + 60), std::min<size_t>(d.size(), m.size)));
    for (u32 i = 0; i < ns; i++) {
      u32 s = so + 40 * i, vs = rdv<u32>(d, s + 8), va = rdv<u32>(d, s + 12), rs = rdv<u32>(d, s + 16), ro = rdv<u32>(d, s + 20);
      u32 n = vs ? std::min(rs, vs) : rs;
      if ((u64)va + n > m.size || (u64)ro + n > d.size()) { err = "bad section in " + p; return false; }
      if (n) memcpy(&image[at + va], &d[ro], n);
      if (!memcmp(&d[s], ".text", 6)) { m.textLo = at + va; m.textHi = at + va + vs; }
      if (!memcmp(&d[s], "il2cpp", 7)) { m.textHi = at + va + vs; m.plainLo = at + va; m.plainHi = at + va + vs; }  // generated C# code follows .text directly
    }
    auto dir = [&](int i) { return rdv<u32>(d, opt + 112 + 8 * i); };
    auto dsz = [&](int i) { return rdv<u32>(d, opt + 116 + 8 * i); };
    m.pdata = at + dir(3); m.npdata = dsz(3) / 12; m.tls = dir(9) ? at + dir(9) : 0;
    int64_t delta = (int64_t)(BASE + at) - (int64_t)rdv<u64>(d, opt + 24);
    for (u32 r = dir(5), e = r + dsz(5); r && r + 8 <= e;) {
      u32 pg = rdv<u32>(image, at + r), sz = rdv<u32>(image, at + r + 4);
      if (sz < 8) break;
      for (u32 j = 8; j < sz; j += 2) {
        u16 t = rdv<u16>(image, at + r + j);
        if (t >> 12 != 10) continue;
        size_t w = at + pg + (t & 4095);
        if (w + 8 > image.size()) continue;
        u64 v = rdv<u64>(image, w) + delta;
        memcpy(&image[w], &v, 8);
        relocs.push_back((u32)w);
      }
      r += sz;
    }
    if (u32 ex = dir(0)) {
      u32 nn = rdv<u32>(image, at + ex + 24), af = rdv<u32>(image, at + ex + 28), an = rdv<u32>(image, at + ex + 32), ao = rdv<u32>(image, at + ex + 36);
      std::string base = p.substr(p.find_last_of("/\\") + 1);
      for (auto& c : base) c = (char)tolower(c);
      for (u32 i = 0; i < nn; i++) { u32 t = at + rdv<u32>(image, at + af + 4 * rdv<u16>(image, at + ao + 2 * i)); std::string en = (char*)&image[at + rdv<u32>(image, at + an + 4 * i)]; exports[base + "!" + en] = t; m.exports[en] = t; }
    }
    { std::string b2 = p.substr(p.find_last_of("/\\") + 1); for (auto& c : b2) c = (char)tolower(c); m.name = b2; m.tso = b2 != "sandll.dll"; }
    relocEnd.push_back(relocs.size());
    mods.push_back(m);
    files.push_back(std::move(d));
    at += (m.size + 0xffff) & ~0xffffu;
  }
  for (size_t k = 0; k < mods.size(); k++) {
    auto& m = mods[k];
    u32 im = rdv<u32>(files[k], rdv<u32>(files[k], 0x3c) + 24 + 120);
    if (!im) continue;
    for (u32 o = m.rva + im; rdv<u32>(image, o + 12); o += 20) {
      std::string dll = (char*)&image[m.rva + rdv<u32>(image, o + 12)];
      for (auto& c : dll) c = (char)tolower(c);
      u32 ilt = rdv<u32>(image, o), iat = rdv<u32>(image, o + 16);
      if (!ilt) ilt = iat;
      for (u32 i = 0;; i++) {
        u64 v = rdv<u64>(image, m.rva + ilt + 8 * i), tgt;
        if (!v) break;
        std::string nm = v >> 63 ? "#" + std::to_string(v & 0xffff) : std::string((char*)&image[m.rva + (u32)v + 2]), key = dll + "!" + nm;
        auto e = exports.find(key);
        if (e != exports.end()) tgt = BASE + e->second;
        else {
          auto it = impIdx.find(key);
          int ix;
          if (it != impIdx.end()) ix = it->second;
          else {
            ix = (int)imports.size();
            impIdx[key] = ix;
            imports.push_back({dll, nm, THUNKS + 16 * (u32)ix});
          }
          tgt = BASE + imports[ix].thunkRva;
        }
        memcpy(&image[m.rva + iat + 8 * i], &tgt, 8);
      }
    }
  }
  imports.push_back({"rt", "SrwWake", THUNKS + 16 * (u32)imports.size()});
  // Burst's SSE2 code calls a sine/cosine helper that was built for AVX (also in the original); a native one takes its place.
  for (auto& m : mods) if (m.name == "lib_burst_generated.dll") {
    static const uint8_t old[11] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20}; uint8_t* q = &image[m.rva + 0x1350]; if (memcmp(q, old, sizeof old)) continue;
    u64 t = BASE + THUNKS + 16 * (u64)imports.size(); imports.push_back({"rt", "BurstSinCos", THUNKS + 16 * (u32)imports.size()}); static const uint8_t jmp[6] = {0xFF, 0x25, 0, 0, 0, 0}; memcpy(q, jmp, 6); memcpy(q + 6, &t, 8);
  }
  // The C library's fmod switches to x87 code when its arguments are far apart; the native fmod takes the place of each copy.
  static const uint8_t x87[12] = {0xDD, 0x44, 0x24, 0x40, 0xDD, 0x44, 0x24, 0x30, 0xDB, 0xE2, 0x66, 0x0F}, head[13] = {0x48, 0x81, 0xEC, 0xB8, 0, 0, 0, 0x66, 0x0F, 0x7F, 0x74, 0x24, 0x50};
  for (auto& m : mods) if (m.name == "unityplayer.dll" || m.name == "gameassembly.dll") for (uint8_t *b = &image[0] + m.textLo, *e = &image[0] + m.textHi - sizeof x87, *q = b + 0x1F0; q < e; q++) {
    if (*q != 0xDD || memcmp(q, x87, sizeof x87) || memcmp(q - 0x1F0, head, sizeof head)) continue;
    u64 t = BASE + THUNKS + 16 * (u64)imports.size(); imports.push_back({"rt", "Fmod", THUNKS + 16 * (u32)imports.size()}); uint8_t* f = q - 0x1F0; f[0] = 0xFF; f[1] = 0x25; memset(f + 2, 0, 4); memcpy(f + 6, &t, 8);
  }
  return true;
}

static void saveAll(Asm& A) { for (int i = 0; i < 16; i += 2) { A.stpx(i, i + 1, CX, i * 8); A.stpq(i, i + 1, CX, 0x80 + i * 16); } }
static void loadAll(Asm& A) { for (int i = 0; i < 16; i += 2) { A.stpq(i, i + 1, CX, 0x80 + i * 16, 1); A.stpx(i, i + 1, CX, i * 8, 1); } }
static const u32 PUSHFP = 0xA9BF7BFDu, POPFP = 0xA8C17BFDu, RET_ = 0xD65F03C0u, BLR_ = 0xD63F0000u;
static void trapCode(Asm& A) {
  // trap stub: x17 = guest address that could not be executed; the runtime may emulate and return
  A.w(PUSHFP); saveAll(A); A.mov(1, 1, T1); A.mov(1, 0, CX); A.lsu(3, 0, 1, T0, CX, 0x1B0); A.w(BLR_ | T0 << 5); loadAll(A); A.w(POPFP); A.w(RET_);
}
// The most used system calls, answered without leaving translated code. False: no short cut. Positions in slow go on to the real function.
// Layouts: thread block +0x48 id, +0x68 last error, +0x1480 slots; critical section {state, owner, depth}; reader/writer lock {state, waiters} (win_sync.cpp)
static bool fastCall(Asm& A, const std::string& n, std::vector<size_t>& slow, int wake, size_t hostStub) {
  auto L = [&](int t, int b, u32 off) { A.lsu(2, 0, 1, t, b, off); }; auto S = [&](int t, int b, u32 off) { A.lsu(2, 0, 0, t, b, off); }; auto teb = [&](int t) { A.lsu(3, 0, 1, t, CX, 0x180); };
  auto done = [&] { A.addsubi(1, 0, 0, RSP, RSP, 8); A.w(RET_); }; auto cas = [&](u32 op, int s, int t) { A.w(op | s << 16 | 1 << 5 | t); }; const u32 CASA = 0x88E07C00, CASAL = 0x88E0FC00;
  if (n == "TlsGetValue" || n == "FlsGetValue") { A.addsubi(0, 1, 1, 31, 1, 1088); slow.push_back(A.bc(2)); teb(T0); A.mov(0, S0, 1); S(31, T0, 0x68); A.addsubi(1, 0, 0, T0, T0, 1, 1); A.addsubi(1, 0, 0, T0, T0, 0x480); A.lsr_(3, 0, 1, 0, T0, S0, 1); done(); return true; }
  if (n == "GetCurrentThreadId") { teb(T0); L(0, T0, 0x48); done(); return true; } if (n == "GetLastError") { teb(T0); L(0, T0, 0x68); done(); return true; } if (n == "SetLastError") { teb(T0); S(1, T0, 0x68); done(); return true; }
  if (n == "EnterCriticalSection") {
    teb(T0); L(S0, T0, 0x48); L(S1, 1, 4); A.addsub(0, 1, 1, 31, S1, S0); size_t ne = A.bc(1); L(S1, 1, 8); A.addsubi(0, 0, 0, S1, S1, 1); S(S1, 1, 8); done();
    A.here(ne); A.movi(0, S1, 0); A.movi(0, S2, 1); cas(CASA, S1, S2); slow.push_back(A.cbz(0, 1, S1)); S(S0, 1, 4); S(S2, 1, 8); done(); return true;
  }
  if (n == "LeaveCriticalSection") {
    L(S1, 1, 8); A.addsubi(0, 1, 1, 31, S1, 1); size_t last = A.bc(0); A.addsubi(0, 1, 0, S1, S1, 1); S(S1, 1, 8); done(); A.here(last); L(S2, 1, 0); A.addsubi(0, 1, 1, 31, S2, 1); slow.push_back(A.bc(1));
    L(S3, 1, 4); S(31, 1, 4); S(31, 1, 8); cas(CASAL, S2, 31); A.addsubi(0, 1, 1, 31, S2, 1); size_t bad = A.bc(1); done(); A.here(bad); S(S3, 1, 4); S(S1, 1, 8); slow.push_back(A.b()); return true;
  }
  if (n == "AcquireSRWLockExclusive") { A.movi(0, S0, 0); A.movi(0, S1, 0xffffffff); cas(CASA, S0, S1); slow.push_back(A.cbz(0, 1, S0)); done(); return true; }
  if (n == "AcquireSRWLockShared") { L(S0, 1, 0); A.addsubi(0, 0, 1, 31, S0, 1); slow.push_back(A.bc(0)); A.addsubi(0, 0, 0, S1, S0, 1); A.mov(0, S2, S0); cas(CASA, S2, S1); A.addsub(0, 1, 1, 31, S2, S0); slow.push_back(A.bc(1)); done(); return true; }
  if (n == "ReleaseSRWLockExclusive" || n == "ReleaseSRWLockShared") {
    L(S0, 1, 0); if (n == "ReleaseSRWLockShared") { A.addsubi(0, 1, 0, S1, S0, 1); A.addsubi(0, 0, 1, 31, S0, 1); slow.push_back(A.bc(0)); } else A.movi(0, S1, 0);
    A.mov(0, S2, S0); cas(CASAL, S2, S1); A.addsub(0, 1, 1, 31, S2, S0); slow.push_back(A.bc(1)); size_t held = A.cbz(0, 1, S1); A.addsubi(1, 0, 0, T0, 1, 4); A.w(0x88DFFC00u | T0 << 5 | S0); size_t w = A.cbz(0, 1, S0); A.here(held); done(); A.here(w); A.movi(0, T1, (u32)wake); A.patch(A.b(), hostStub); return true;
  }
  return false;
}
static void emitStubs(Asm& A, Recomp& R) {
  A.w(0xD4200000u | 0xBAD << 5);
  // host call stub: w17 = import index; pops the guest return address like a ret
  size_t hostStub = A.pos();
  A.w(PUSHFP); saveAll(A); A.mov(0, 1, T1); A.mov(1, 0, CX); A.addsubi(1, 0, 0, T0, 31, 0); A.lsu(3, 0, 0, T0, CX, 0x188);
  A.lsu(3, 0, 1, T0, CX, 0x1A8); A.w(BLR_ | T0 << 5); loadAll(A); A.w(POPFP); A.addsubi(1, 0, 0, RSP, RSP, 8); A.w(RET_);
  // void enter(Ctx*, const void* code)
  R.enterOff = u32(A.pos() * 4);
  A.w(PUSHFP);
  for (int i = 19; i < 29; i += 2) A.w(0xA9BF0000u | (i + 1) << 10 | 31 << 5 | i);
  for (int i = 8; i < 16; i += 2) A.w(0x6DBF0000u | (i + 1) << 10 | 31 << 5 | i);
  A.mov(1, CX, 0); A.mov(1, T0, 1);
  A.stpx(IB, CB, CX, 0x190, 1); A.lsu(3, 0, 1, TB, CX, 0x1A0);
  A.addsubi(1, 0, 0, T1, 31, 0); A.lsu(3, 0, 0, T1, CX, 0x1B8);
  loadAll(A); A.w(BLR_ | T0 << 5); saveAll(A);
  for (int i = 14; i >= 8; i -= 2) A.w(0x6CC10000u | (i + 1) << 10 | 31 << 5 | i);
  for (int i = 27; i >= 19; i -= 2) A.w(0xA8C10000u | (i + 1) << 10 | 31 << 5 | i);
  A.w(POPFP); A.w(RET_);
  // void resume(Ctx*, const void* code, u64 sp, u64 lr): continue guest code after an exception, dropping host frames below sp
  R.resumeOff = u32(A.pos() * 4);
  A.mov(1, CX, 0); A.mov(1, T0, 1); A.addsubi(1, 0, 0, 31, 2, 0); A.mov(1, LR, 3);
  A.stpx(IB, CB, CX, 0x190, 1); A.lsu(3, 0, 1, TB, CX, 0x1A0); loadAll(A); A.w(0xD61F0000u | T0 << 5);
  int wake = -1; for (size_t i = 0; i < R.imports.size(); i++) if (R.imports[i].name == "SrwWake") wake = (int)i;
  for (u32 i = 0; i < Recomp::NTHUNK; i++) {
    R.map.push_back({Recomp::THUNKS + 16 * i, u32(A.pos() * 4)}); std::vector<size_t> slow; if (R.fast && i < R.imports.size()) fastCall(A, R.imports[i].name, slow, wake, hostStub);
    for (size_t s : slow) A.here(s); A.movi(0, T1, i); A.patch(A.b(), hostStub);
  }
}

void Recomp::translate() {
  struct Out { std::vector<u32> c, miss; std::vector<std::pair<u32, u32>> m; Stats s; };
  std::vector<Out> o(mods.size());
  std::vector<std::thread> th;
  for (size_t k = 0; k < mods.size(); k++) th.emplace_back([&, k] { translateModule(k, o[k].c, o[k].m, o[k].s, o[k].miss); });
  for (auto& t : th) t.join();
  // shared stubs first: offset 0 is never a valid target
  Asm A;
  emitStubs(A, *this);
  code = std::move(A.c); stubEnd = (u32)code.size() * 4;
  for (auto& q : o) {
    u32 at = (u32)code.size() * 4;
    code.insert(code.end(), q.c.begin(), q.c.end());
    for (auto& e : q.m) map.push_back({e.first, e.second + at});
    st.insns += q.s.insns; st.unhandled += q.s.unhandled; st.tables += q.s.tables; st.tableTargets += q.s.tableTargets; st.kindConflicts += q.s.kindConflicts;
    for (auto& e : q.s.missing) st.missing[e.first] += e.second;
    missRva.insert(missRva.end(), q.miss.begin(), q.miss.end());
    q = Out{};
  }
}

// Addresses that only the exception tables mention: cleanup code, filters, catch blocks and the places where execution goes on.
static void ehTargets(const std::vector<uint8_t>& im, const Module& m, std::vector<u32>& out) {
  auto R = [&](u32 r) { return rdv<u32>(im, m.rva + r); }; auto put = [&](u32 r) { if (r > 1 && r < m.size) out.push_back(m.rva + r); };
  auto comp = [&](u32& p) { u32 v = R(p), b = v & 15; if (!(b & 1)) { p += 1; return v >> 1 & 0x7f; } if (!(b & 2)) { p += 2; return v >> 2 & 0x3fff; } if (!(b & 4)) { p += 3; return v >> 3 & 0x1fffff; } if (!(b & 8)) { p += 4; return v >> 4; } p += 1; v = R(p); p += 4; return v; };
  std::map<u64, int> done;  // equal functions share one table, and it holds offsets from the function
  for (u32 i = 0; i < m.npdata; i++) {
    u32 b = rdv<u32>(im, m.pdata + 12 * i), e = rdv<u32>(im, m.pdata + 12 * i + 4), u = rdv<u32>(im, m.pdata + 12 * i + 8); if (!b || u & 1 || u >= m.size) continue;
    uint8_t v = im[m.rva + u]; if (!(v >> 3 & 3)) continue; u32 q = u + 4 + 2 * ((im[m.rva + u + 2] + 1) & ~1), d = q + 4, n = R(d);
    bool scope = n > 0 && n < 2000; for (u32 k = 0; scope && k < n; k++) { u32 s = R(d + 4 + 16 * k), t = R(d + 8 + 16 * k), j = R(d + 16 + 16 * k); scope = s >= b && s <= t && t <= e && (!j || (j >= b - 0x10000 && j < e + 0x10000)); }
    if (scope) { for (u32 k = 0; k < n; k++) { put(R(d + 12 + 16 * k)); put(R(d + 16 + 16 * k)); } continue; }
    if (n < 0x1000 || n >= m.size || done[(u64)n << 32 | b]++) continue; u32 f = n, mg = R(f);
    if ((mg & 0x1fffffff) >= 0x19930520 && (mg & 0x1fffffff) <= 0x19930522) {
      u32 ns = R(f + 4), um = R(f + 8), nt = R(f + 12), tm = R(f + 16); if (ns > 5000 || nt > 5000) continue;
      for (u32 k = 0; k < ns; k++) put(R(um + 8 * k + 4));
      for (u32 k = 0; k < nt; k++) { u32 nc = R(tm + 20 * k + 12), ha = R(tm + 20 * k + 16); for (u32 j = 0; j < nc && j < 500; j++) put(R(ha + 20 * j + 12)); }
      continue;
    }
    u32 p = f; uint8_t h = im[m.rva + p++]; if (h & 0x80) continue; if (h & 4) comp(p); u32 um = 0, tm = 0; if (h & 8) { um = R(p); p += 4; } if (h & 16) { tm = R(p); p += 4; }
    if (um && um < m.size) { p = um; u32 k = comp(p); for (u32 j = 0; j < k && j < 5000; j++) { u32 t = comp(p) & 3; if (t) { put(R(p)); p += 4; if (t != 3) comp(p); } } }
    if (tm && tm < m.size) { p = tm; u32 k = comp(p); for (u32 j = 0; j < k && j < 5000; j++) { comp(p); comp(p); comp(p); u32 a = R(p); p += 4; if (a >= m.size) break; u32 q2 = a, c = comp(q2); for (u32 x = 0; x < c && x < 500; x++) { uint8_t hh = im[m.rva + q2++]; if (hh & 1) comp(q2); if (hh & 2) q2 += 4; if (hh & 4) comp(q2); put(R(q2)); q2 += 4; for (int y = hh >> 4 & 3; y > 0; y--) { if (hh & 8) { put(R(q2)); q2 += 4; } else put(b + comp(q2)); } } } }
  }
}

void Recomp::translateModule(size_t mk, std::vector<u32>& code, std::vector<std::pair<u32, u32>>& map, Stats& st, std::vector<u32>& missRva) {
  const Module& MM = mods[mk];
  const u32 LO = MM.textLo;
  auto inText = [&](u64 r) { return r >= MM.textLo && r < MM.textHi; };
  const size_t N = MM.textHi - LO + 16;
  struct Fn { u32 b, e; };
  struct Node { u32 rva, next, target; bool term, jcc, call; };
  std::vector<int32_t> at(N, -1);
  std::vector<uint8_t> seen(N, 0);
  std::vector<u32> order, work;
  std::vector<Fn> fn;
  Insn pre;
  auto add = [&](u64 r) { if (inText(r) && !seen[r - LO]) work.push_back((u32)r); };
  {
    auto& m = MM;
    add(m.entry);
    for (auto& e : m.exports) if (inText(e.second) && decode(&image[e.second], 15, pre)) add(e.second);
    for (u32 i = 0; i < m.npdata; i++) {
      u32 b = rdv<u32>(image, m.pdata + 12 * i), e = rdv<u32>(image, m.pdata + 12 * i + 4);
      if (b) { fn.push_back({m.rva + b, m.rva + e}); add(m.rva + b); }
    }
  }
  { std::vector<u32> eh; ehTargets(image, MM, eh); for (u32 r : eh) if (inText(r) && decode(&image[r], 15, pre)) add(r); }
  std::sort(fn.begin(), fn.end(), [](const Fn& a, const Fn& b) { return a.b < b.b; });
  for (size_t i = mk ? relocEnd[mk - 1] : 0; i < relocEnd[mk]; i++) add(rdv<u64>(image, relocs[i]) - BASE);
  // MSVC switch: mov ecx,[base+idx*4+table]; add rcx,base; jmp rcx. Entries are image-relative.
  auto scanTable = [&](u32 start, u32 jmp, const Module& m) {
    Insn y;
    u32 t = 0;
    for (u32 p = start; p < jmp && decode(&image[p], 15, y); p += y.i.length) {
      auto& q = y.o[1];
      if ((y.i.mnemonic == ZYDIS_MNEMONIC_MOV || y.i.mnemonic == ZYDIS_MNEMONIC_MOVSXD) && q.type == ZYDIS_OPERAND_TYPE_MEMORY && q.mem.scale == 4 && q.mem.base != ZYDIS_REGISTER_NONE && q.size == 32 && q.mem.disp.value > 0x1000 && (u64)q.mem.disp.value < m.size) t = m.rva + (u32)q.mem.disp.value;
    }
    if (!t) {
      bool sus = false;
      for (u32 p = start; p < jmp && decode(&image[p], 15, y); p += y.i.length) sus = y.i.mnemonic == ZYDIS_MNEMONIC_ADD && p + y.i.length == jmp;
      if (sus) { st.missing["(switch without table?)"]++; missRva.push_back(jmp); }
      return;
    }
    st.tables++;
    u32 lo = jmp > 0x8000 ? jmp - 0x8000 : 0, hi = jmp + 0x8000;
    auto it = std::upper_bound(fn.begin(), fn.end(), jmp, [](u32 v, const Fn& f) { return v < f.b; });
    if (it != fn.begin() && jmp < (it - 1)->e) {  // unwind info may split one function into adjacent ranges
      size_t i = it - fn.begin() - 1, j = i;
      while (i > 0 && fn[i - 1].e == fn[i].b) i--;
      while (j + 1 < fn.size() && fn[j + 1].b == fn[j].e) j++;
      lo = fn[i].b; hi = fn[j].e;
    }
    const bool inT = inText(t);  // small tables of hand written code sit in .rdata
    for (u32 q = t; q + 4 <= (inT ? m.textHi : m.rva + m.size); q += 4) {
      u32 e = m.rva + rdv<u32>(image, q);
      if (e < lo || e >= hi || (e >= t && e <= q) || !decode(&image[e], 15, y)) break;
      add(e);
      st.tableTargets++;
    }
  };
  Insn x, tmp;
  while (!work.empty()) {
    u32 r = work.back();
    work.pop_back();
    u32 hist[16];
    int hn = 0;
    while (inText(r) && !seen[r - LO]) {
      seen[r - LO] = 1;
      order.push_back(r);
      if (!decode(&image[r], 15, x)) break;
      hist[hn++ & 15] = r;
      u32 nx = r + x.i.length;
      const Module* m = &MM;
      for (int k = 0; k < x.i.operand_count_visible; k++) {
        auto& o = x.o[k];
        if (o.type == ZYDIS_OPERAND_TYPE_MEMORY && o.mem.base == ZYDIS_REGISTER_RIP && x.i.mnemonic == ZYDIS_MNEMONIC_LEA) {
          u64 t = (u64)(int64_t)(nx + o.mem.disp.value);
          if (inText(t) && decode(&image[t], 15, tmp)) add(t);
        }
        if (o.type == ZYDIS_OPERAND_TYPE_IMMEDIATE && o.imm.is_relative) add((u64)(int64_t)(nx + o.imm.value.s));
      }
      if (x.i.mnemonic == ZYDIS_MNEMONIC_JMP && x.o[0].type == ZYDIS_OPERAND_TYPE_REGISTER) scanTable(hist[hn > 16 ? hn & 15 : 0], r, *m);
      if (isTerm(x)) break;
      r = nx;
    }
  }
  std::sort(order.begin(), order.end());
  const size_t n = order.size();
  st.insns = n;
  for (size_t i = 0; i < n; i++) at[order[i] - LO] = (int)i;
  auto idx = [&](u32 r) { return inText(r) ? at[r - LO] : -1; };

  std::vector<Node> nd(n);
  std::vector<uint8_t> fr(n), fw(n), fk(n), lo(n, 0), li(n, 0), bad(n, 0), isFp(n, 0);
  for (size_t i = 0; i < n; i++) {
    Node& q = nd[i];
    q = {order[i], order[i] + 1, 0, true, false, false};
    if (!decode(&image[q.rva], 15, x)) { bad[i] = 1; continue; }
    q.next = q.rva + x.i.length;
    u32 a, b, c;
    flagsOf(x, a, b, c);
    q.term = isTerm(x); q.jcc = isJcc(x); q.call = isCall(x);
    fr[i] = (uint8_t)a; fw[i] = (uint8_t)b; fk[i] = (uint8_t)(q.call ? FALL : c);
    auto mn = x.i.mnemonic;
    isFp[i] = mn == ZYDIS_MNEMONIC_COMISS || mn == ZYDIS_MNEMONIC_UCOMISS || mn == ZYDIS_MNEMONIC_COMISD || mn == ZYDIS_MNEMONIC_UCOMISD;
    if ((q.term || q.jcc || q.call) && x.o[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && x.o[0].imm.is_relative) q.target = (u32)(q.next + x.o[0].imm.value.s);
  }
  for (bool ch = true; ch;) {  // backward: which flags are needed later
    ch = false;
    for (size_t k = n; k-- > 0;) {
      Node& q = nd[k];
      u32 o = 0;
      int j;
      if (!q.term && (j = idx(q.next)) >= 0) o |= li[j];
      if (q.target && !q.call && (j = idx(q.target)) >= 0) o |= li[j];
      u32 in = fr[k] | (o & ~(u32)fk[k]);
      if (o != lo[k] || in != li[k]) { lo[k] = (uint8_t)o; li[k] = (uint8_t)in; ch = true; }
    }
  }
  std::vector<int8_t> ki(n, KNone);  // forward: flag layout on entry
  for (bool ch = true; ch;) {
    ch = false;
    for (size_t i = 0; i < n; i++) {
      int out = fw[i] & lo[i] ? (isFp[i] ? KFp : KInt) : ki[i];
      if (out == KNone) continue;
      auto push = [&](u32 r) {
        int j = idx(r);
        if (j < 0 || !li[j] || ki[j] == out || ki[j] == KBad) return;
        ki[j] = ki[j] == KNone ? (int8_t)out : (int8_t)KBad;
        ch = true;
      };
      if (!nd[i].term) push(nd[i].next);
      if (nd[i].target && !nd[i].call) push(nd[i].target);
    }
  }

  // ---- emission
  Asm A;
  A.c.reserve(n * 2);
  struct Fix { size_t at; u32 rva; int kind = KNone; };  // kind: flag layout at the source of the branch
  std::vector<Fix> fix;
  std::vector<u32> off(n, 0);
  std::map<u32, size_t> alt;  // conflict nodes: position of the second version, for branches arriving with KInt flags
  auto outKind = [&](size_t i) { return fw[i] & lo[i] ? (isFp[i] ? (int)KFp : (int)KInt) : (int)ki[i]; };
  const u32 RET = 0xD65F03C0u, BLR = 0xD63F0000u, BR = 0xD61F0000u;
  size_t trapStub = A.pos(); trapCode(A);
  // hook stub: w17 = hostcall index; the runtime may change guest registers. x19 and x20 survive the call
  std::map<u32, u32> hookAt; for (auto& h : hooks) if (h.rva >= LO && h.rva < MM.textHi) hookAt[h.rva] = h.id;
  size_t hookStub = A.pos();
  if (!hookAt.empty()) { A.w(PUSHFP); saveAll(A); A.mov(0, 1, T1); A.mov(1, 0, CX); A.lsu(3, 0, 1, T0, CX, 0x1A8); A.w(BLR | T0 << 5); loadAll(A); A.w(POPFP); A.w(RET); }
  auto indirect = [&](bool call) {  // guest target in x17
    A.addsub(1, 1, 0, S0, T1, IB);
    A.lsr(1, T0, S0, 28);
    size_t b1 = A.cbz(1, 1, T0);
    A.lsr_(2, 0, 1, T0, TB, S0, 1);
    size_t b2 = A.cbz(0, 0, T0), dn = 0;
    A.addsub(1, 0, 0, T0, CB, T0);
    A.w((call ? BLR : BR) | T0 << 5);
    if (call) dn = A.b();
    A.here(b1); A.here(b2);
    size_t t = call ? A.bl() : A.b();
    A.patch(t, trapStub);
    if (call) A.here(dn);
  };
  auto cbranch = [&](int c, u32 t, u32 r) {
    if (std::abs((int64_t)t - (int64_t)r) < 60000) fix.push_back({A.bc(c), t});
    else { size_t s = A.bc(inv(c)); fix.push_back({A.b(), t}); A.here(s); }
  };
  auto emitJcc = [&](Node& q, ZydisMnemonic M, int kind) {
    if (M == ZYDIS_MNEMONIC_JRCXZ || M == ZYDIS_MNEMONIC_JECXZ) { size_t s = A.cbz(M == ZYDIS_MNEMONIC_JRCXZ, 1, 1); fix.push_back({A.b(), q.target, kind}); A.here(s); return true; }
    int cc = Emit::ccOf(M), c = cc < 0 ? -1 : Emit::map(kind, cc);
    if (c == -1) return false;
    size_t f0 = fix.size();
    if (c >= 0) cbranch(c, q.target, q.rva);
    else if (c == -2) { cbranch(EQ, q.target, q.rva); cbranch(VS, q.target, q.rva); }
    else { size_t s1 = A.bc(EQ), s2 = A.bc(VS); fix.push_back({A.b(), q.target}); A.here(s1); A.here(s2); }
    for (; f0 < fix.size(); f0++) fix[f0].kind = kind;
    return true;
  };
  for (size_t i = 0; i < n; i++) {
    Node& q = nd[i];
    off[i] = u32(A.pos());
    if (bad[i]) { A.w(0xD4200000u | 0xBAD << 5); continue; }
    decode(&image[q.rva], 15, x);
    g_tso = MM.tso && !(q.rva >= MM.plainLo && q.rva < MM.plainHi) ? tsoLevel : 0;
    auto M = x.i.mnemonic;
    int kind = ki[i] == KNone ? KInt : ki[i];
    if (M == ZYDIS_MNEMONIC_INT3) { A.w(0xD4200000u | 0xCC << 5); continue; }  // padding after calls that do not return
    auto miss = [&] {
      st.missing[ZydisMnemonicGetString(M)]++; st.unhandled++; missRva.push_back(q.rva);
      A.movi(1, T1, q.rva); A.addsub(1, 0, 0, T1, IB, T1);
      size_t t = A.bl(); A.patch(t, trapStub);
    };
    if (poll && (q.jcc || M == ZYDIS_MNEMONIC_JMP) && q.target && q.target <= q.rva) {  // test hosts only: a safe place to change threads. Flags stay untouched
      A.lsu(2, 0, 1, T0, CX, 0x1C8); size_t s = A.cbz(0, 0, T0); A.lsu(3, 0, 1, T0, CX, 0x1D0); A.w(0x10000040u | T1); A.w(0xD61F0000u | T0 << 5); A.here(s);
    }
    if (auto h = hookAt.find(q.rva); h != hookAt.end()) {  // keeps the flags and the return address
      A.lsu(3, 0, 1, T1, CX, 0x1D8); A.lsu(2, 0, 1, T1, T1, h->second * 4); size_t off1 = A.cbz(0, 0, T1);
      A.w(0xD53B4200u | S0); A.mov(1, S1, LR); A.movi(0, T1, 0x10000 + h->second); A.patch(A.bl(), hookStub); A.w(0xD51B4200u | S0); A.mov(1, LR, S1);
      A.here(off1);
    }
    bool conflict = ki[i] == KBad && fr[i];
    if (conflict) {  // reached with both flag layouts: emit one version per layout
      st.kindConflicts++;
      if (lo[i] || q.term || q.call) { miss(); continue; }
      bool fall = i > 0 && nd[i - 1].next == q.rva && !nd[i - 1].term;
      size_t over = 0;
      if (fall && outKind(i - 1) == KInt) over = A.b();  // fallthrough carries integer flags: skip to the second version
      off[i] = u32(A.pos());
      int ko; auto one = [&](int k) { return q.jcc ? emitJcc(q, M, k) : emitOne(A, x, q.rva, 0, k, ko); };  // a jump, or a setcc/cmovcc after which nobody needs the flags
      bool good = one(KFp);
      fix.push_back({A.b(), q.next});
      if (over) A.here(over);
      alt[q.rva] = A.pos();
      if (!good || !one(KInt)) miss();
    }
    else if (q.call || M == ZYDIS_MNEMONIC_JMP) {
      if (!q.target) {
        Emit e;
        e.rva = q.rva; e.x = &x;
        if (x.o[0].size != 64) { miss(); continue; }
        int r = e.rv(x.o[0], 64, T1);
        if (!e.ok) { miss(); continue; }
        if (r != T1) e.a.mov(1, T1, r);
        A.c.insert(A.c.end(), e.a.c.begin(), e.a.c.end());
      }
      if (!q.call) { if (q.target) fix.push_back({A.b(), q.target, outKind(i)}); else indirect(false); continue; }
      A.w(0xA9BF0000u | RSP << 10 | 31u << 5 | LR);  // host frame: {lr, guest rsp}, used for unwinding
      if (q.next < (1 << 24)) { A.addsubi(1, 0, 0, S0, IB, q.next >> 12, 1); A.addsubi(1, 0, 0, S0, S0, q.next & 4095); }
      else { A.movi(1, S0, q.next); A.addsub(1, 0, 0, S0, IB, S0); }
      A.lsi(3, 0, 0, S0, RSP, -8, 3);
      if (q.target) fix.push_back({A.bl(), q.target}); else indirect(true);
      A.lsi(3, 0, 1, LR, 31, 16, 1);
    } else if (M == ZYDIS_MNEMONIC_RET) {
      u32 k = 8 + (x.i.operand_count_visible ? (u32)x.o[0].imm.value.u : 0);
      if (k < 4096) A.addsubi(1, 0, 0, RSP, RSP, k);
      A.w(RET);
    } else if (q.jcc) {
      if (!emitJcc(q, M, kind)) miss();
    } else if (q.term) miss();
    else { int ko; if (!emitOne(A, x, q.rva, lo[i], kind, ko)) miss(); }
    if (!q.term && (i + 1 >= n || nd[i + 1].rva != q.next)) fix.push_back({A.b(), q.next, outKind(i)});
  }
  for (auto& f : fix) {
    int j = idx(f.rva);
    auto al = alt.find(f.rva);
    if (al != alt.end() && f.kind == KInt) { A.patch(f.at, al->second); continue; }
    if (j < 0) { st.missing["(branch to undecoded)"]++; A.patch(f.at, trapStub); }
    else A.patch(f.at, off[j]);
  }
  for (size_t i = 0; i < n; i++) if (!bad[i]) map.push_back({nd[i].rva, off[i] * 4});
  code = std::move(A.c);
}
