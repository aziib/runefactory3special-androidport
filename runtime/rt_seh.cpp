// Windows exceptions over guest memory: table driven unwinding, dispatch to the handlers inside the game's DLLs, and continuing at a catch block.
#include "guest.h"
#include <algorithm>
struct Fn { u32 b, e, u; };
struct Rec { u32 code, flags; Rec* next; u64 addr; u32 n, pad; u64 info[15]; };
struct Disp { u64 pc, base; const Fn* fn; u64 est, target; Context* cx; u64 handler; void* data; void* hist; u32 scope, fill; };
enum { EF_NONCONT = 1, EF_UNWIND = 2, EF_EXIT = 4, EF_TARGET = 0x20, EF_COLLIDED = 0x40 };
static const Fn* lookup(u64 ip, u64& base) {
  const Module* m = mod_at(ip); if (!m) return nullptr; base = Recomp::BASE + m->rva; u32 r = (u32)(ip - base); const Fn* t = (const Fn*)(Recomp::BASE + m->pdata); size_t lo = 0, hi = m->npdata;
  while (lo < hi) { size_t k = (lo + hi) / 2; if (r < t[k].b) hi = k; else if (r >= t[k].e) lo = k + 1; else { const Fn* f = &t[k]; while (f->u & 1) f = (const Fn*)(base + (f->u & ~1u)); return f; } } return nullptr;
}
static const Fn* primary(u64 base, const Fn* f) { for (;;) { const u8* u = (const u8*)(base + f->u); if (!(u[0] >> 3 & 4)) return f; f = (const Fn*)(u + 4 + 2 * ((u[2] + 1) & ~1)); } }
// Steps out of one function. Same contract as RtlVirtualUnwind.
u64 seh_unwind(u32 type, u64 base, u64 ip, const void* fnp, Context* c, void** data, u64* est) {
  const Fn* f = (const Fn*)fnp; u32 rva = (u32)(ip - base); const u8* u = (const u8*)(base + f->u); int fr = u[3] & 15; u32 off = rva - f->b; bool prolog = off < u[1];
  auto pop = [&]() { u64 v = *(u64*)c->gpr[4]; c->gpr[4] += 8; return v; };
  // frame base
  if (!fr) *est = c->gpr[4];
  else if (!prolog || (u[0] & 0x20)) *est = c->gpr[fr] - (u[3] >> 4) * 16;
  else { int i = 0; const u16* k = (const u16*)(u + 4); while (i < u[2]) { int op = k[i] >> 8 & 15, inf = k[i] >> 12; if (op == 3) break; i += op == 1 ? (inf ? 3 : 2) : op == 4 || op == 6 || op == 8 ? 2 : op == 5 || op == 9 ? 3 : 1; } *est = i < u[2] && off >= (k[i] & 255) ? c->gpr[fr] - (u[3] >> 4) * 16 : c->gpr[4]; }
  // inside an epilogue: finish it by hand
  {
    const u8* p = (const u8*)ip; const u8* q = p; bool ep = false;
    if (q[0] == 0x48 && q[1] == 0x83 && q[2] == 0xC4) q += 4; else if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC4) q += 7;
    else if ((q[0] & 0xFE) == 0x48 && q[1] == 0x8D && (q[2] & 0x38) == 0x20 && fr && ((q[2] & 7) | (q[0] & 1) << 3) == fr) { if ((q[2] & 0xC0) == 0x40) q += 4; else if ((q[2] & 0xC0) == 0x80) q += 7; }
    const u8* body = q; for (;;) { if ((q[0] & 0xF8) == 0x58) q++; else if ((q[0] & 0xF0) == 0x40 && (q[1] & 0xF8) == 0x58) q += 2; else break; }
    if (q[0] == 0xC3 || q[0] == 0xC2 || ((q[0] == 0xF3 || q[0] == 0xF2) && q[1] == 0xC3)) ep = true;
    else if (q[0] == 0xEB || q[0] == 0xE9) { u64 t = q[0] == 0xEB ? (u64)(q + 2 + (int8_t)q[1]) : (u64)(q + 5 + *(const i32*)(q + 1)); u64 r = t - base; if (r < f->b || r >= f->e) { u64 b2; const Fn* g = lookup(t, b2); ep = !g || primary(base, g)->b != primary(base, f)->b; } else ep = r == f->b && !((u[0] >> 3) & 4); }
    else if (q[0] == 0xFF && q[1] == 0x25) ep = true; else if ((q[0] & 0xF8) == 0x48 && q[1] == 0xFF && (q[2] & 0x38) == 0x20) ep = true;
    if (ep) {
      if (body != p) { if (p[1] == 0x83) c->gpr[4] += (u64)(i64)(int8_t)p[3]; else if (p[1] == 0x81) c->gpr[4] += (u64)(i64)*(const i32*)(p + 3); else c->gpr[4] = c->gpr[fr] + (u64)((p[2] & 0xC0) == 0x40 ? (i64)(int8_t)p[3] : (i64)*(const i32*)(p + 3)); }
      for (p = body; p < q;) { if ((p[0] & 0xF8) == 0x58) { c->gpr[p[0] & 7] = pop(); p++; } else { c->gpr[(p[1] & 7) | (p[0] & 1) << 3] = pop(); p += 2; } } c->rip = pop(); return 0;
    }
  }
  bool chained = false;
  for (;;) {
    u = (const u8*)(base + f->u); fr = u[3] & 15; int n = u[2]; const u16* k = (const u16*)(u + 4); bool mach = false;
    for (int i = 0; i < n;) {
      int op = k[i] >> 8 & 15, inf = k[i] >> 12, w = op == 1 ? (inf ? 3 : 2) : op == 4 || op == 6 || op == 8 ? 2 : op == 5 || op == 9 ? 3 : 1;
      if (!chained && prolog && off < (u32)(k[i] & 255)) { i += w; continue; }
      switch (op) {
        case 0: c->gpr[inf] = pop(); break; case 1: c->gpr[4] += inf ? *(const u32*)(k + i + 1) : k[i + 1] * 8u; break; case 2: c->gpr[4] += (u64)inf * 8 + 8; break; case 3: c->gpr[4] = c->gpr[fr] - (u[3] >> 4) * 16; break;
        case 4: c->gpr[inf] = *(u64*)(*est + k[i + 1] * 8u); break; case 5: c->gpr[inf] = *(u64*)(*est + *(const u32*)(k + i + 1)); break; case 6: case 7: break;
        case 8: memcpy(c->xmm[inf], (void*)(*est + k[i + 1] * 16u), 16); break; case 9: memcpy(c->xmm[inf], (void*)(*est + *(const u32*)(k + i + 1)), 16); break;
        case 10: { if (inf) c->gpr[4] += 8; u64* s = (u64*)c->gpr[4]; c->rip = s[0]; c->gpr[4] = s[3]; mach = true; } break;
      }
      i += w;
    }
    if (mach) break;
    if (u[0] >> 3 & 4) { f = (const Fn*)(u + 4 + 2 * ((n + 1) & ~1)); chained = true; continue; }
    c->rip = pop(); break;
  }
  if ((u[0] >> 3 & type & 3) && (!prolog || chained)) { const u32* h = (const u32*)(u + 4 + 2 * ((u[2] + 1) & ~1)); *data = (void*)(h + 1); return base + h[0]; }
  return 0;
}
// Leaves the pseudo frame under a guest_call. False at the bottom of the thread.
static bool cross(Context* c) {
  for (Seg* s = (Seg*)gself()->c.seg; s; s = s->prev) if (s->entryRsp + 8 == c->gpr[4]) {
    if (s->cons) { *c = *s->cons; return true; } if (s->first) return false;
    memcpy(c->gpr, s->regs.gpr, 128); memcpy(c->xmm, s->regs.xmm, 256); c->rip = *(u64*)c->gpr[4]; c->gpr[4] += 8; return true;
  }
  return false;
}
// One step outwards. handler is set when the function asks for it
static bool step(u32 type, Context* c, Disp* d, u64& handler) {
  handler = 0; u64 base = 0; const Fn* f = lookup(c->rip, base); d->pc = c->rip; d->base = base; d->fn = f;
  if (!f) { if (c->rip == g_retAddr) { if (!cross(c)) return false; d->est = 0; return true; } if (c->gpr[4] & 7 || !mod_at(c->rip)) return false; d->est = 0; c->rip = *(u64*)c->gpr[4]; c->gpr[4] += 8; return true; }
  u64 est; handler = seh_unwind(type, base, c->rip, f, c, &d->data, &est); d->est = est; d->handler = handler; return true;
}
static void capture(Context* c) {  // the guest code that made the running host call, just after the call
  Ctx& g = gself()->c; memset(c, 0, sizeof *c); c->flags = 0x10000B; c->mxcsr = 0x1F80; c->eflags = 0x202; c->seg[0] = 0x33; c->seg[5] = 0x2B; memcpy(c->gpr, g.gpr, 128); memcpy(c->xmm, g.xmm, 256); c->rip = *(u64*)g.gpr[4]; c->gpr[4] += 8;
}
[[noreturn]] static void go(Context* c) {
  GThread* t = gself(); Seg* s = (Seg*)t->c.seg; u64 sp = t->c.hostSp + 16, base = t->c.segBase, rsp = c->gpr[4];
  while (s && rsp > s->entryRsp) { sp = s->hostSp + 16; base = s->segBase; s = s->prev; }
  if (!s) fatal("exception: the target stack %llx is in no running call", (unsigned long long)rsp);
  u64 lr = 0; while (sp < base) { u64* f = (u64*)sp; if (f[1] > rsp) break; lr = f[0]; sp += 16; }
  u64 code = guest_code(c->rip); if (!lr || !code) fatal("exception: cannot continue at %llx (lr %llx)", (unsigned long long)c->rip, (unsigned long long)lr);
  t->c.segBase = base; t->c.seg = (u64)s; memcpy(t->c.gpr, c->gpr, 128); memcpy(t->c.xmm, c->xmm, 256); host_resume(&t->c, code, sp, lr, s);
}
[[noreturn]] static void restore(Context* c, Rec* r) {
  if (r && r->code == 0x80000029 && r->n) { u64 ip = guest_call_ex(c, r->info[0], {(u64)r}); c->rip = ip; }
  else if (r && r->code == 0x80000026 && r->n) { u64* j = (u64*)r->info[0]; static const int R[8] = {3, 4, 5, 6, 7, 12, 13, 14}; for (int i = 0; i < 8; i++) c->gpr[R[i]] = j[1 + i]; c->gpr[15] = j[9]; c->rip = j[10]; memcpy(c->xmm[6], j + 12, 160); }
  go(c);
}
static u64 raised = 0;
static std::string describe(Rec* r) {
  char b[300]; snprintf(b, sizeof b, "%08x at guest %llx", r->code, (unsigned long long)(r->addr - Recomp::BASE)); std::string s = b;
  if (r->code == 0xE06D7363 && r->n >= 4 && r->info[2]) { u64 ib = r->info[3]; const i32* ti = (const i32*)r->info[2]; const i32* ca = (const i32*)(ib + (u32)ti[3]); if (ca[0] > 0) { const i32* ct = (const i32*)(ib + (u32)ca[1]); s += " "; s += (const char*)(ib + (u32)ct[1] + 16); } } return s;
}
void seh_raise(u32 code, u32 flags, u32 n, const u64* a) {
  Context cx; capture(&cx); Rec r{}; r.code = code; r.flags = flags & EF_NONCONT; r.addr = cx.rip; r.n = a ? std::min(n, 15u) : 0; for (u32 i = 0; i < r.n; i++) r.info[i] = a[i];
  if (code == 0x406D1388) return;  // names a thread for a debugger
  if (raised++ < 20 || cfg.trace) rlog("exception %s", describe(&r).c_str());
  Context c = cx; Disp d{}; u64 h; d.cx = &c;
  for (int i = 0; i < 100000; i++) {
    if (!step(1, &c, &d, h)) break; if (!h) continue;
    d.scope = 0; u32 v = (u32)guest_call(h, {(u64)&r, d.est, (u64)&cx, (u64)&d}); if (v == 0) { go(&cx); } if (v == 3) { c = *d.cx; d.cx = &c; }
  }
  u64 t[24]; int k = seh_trace(t, 24, true); std::string s; for (int i = 0; i < k; i++) { char b[24]; snprintf(b, 24, " %llx", (unsigned long long)(t[i] - Recomp::BASE)); s += b; } fatal("nobody handles exception %s; called from%s", describe(&r).c_str(), s.c_str());
}
static void unwindEx(u64 frame, u64 ip, Rec* rec, u64 ret, Context* old, void* hist) {
  Rec own{}; capture(old); if (!rec) { own.code = 0xC0000027; own.addr = old->rip; rec = &own; } u32 fl = rec->flags | EF_UNWIND | (frame ? 0 : EF_EXIT); Disp d{}; d.target = ip; d.hist = hist;
  for (int i = 0; i < 100000; i++) {
    Context next = *old; u64 h; if (!step(2, &next, &d, h)) fatal("unwinding ran past the first frame (wanted %llx)", (unsigned long long)frame);
    bool last = d.est == frame && frame; if (last) fl |= EF_TARGET;
    if (h) { rec->flags = fl; old->gpr[0] = ret; d.cx = old; d.scope = 0; u32 v = (u32)guest_call(h, {(u64)rec, d.est, (u64)old, (u64)&d}); if (v != 1) fatal("handler %llx answered %u while unwinding", (unsigned long long)(h - Recomp::BASE), v); }
    if (last) break; *old = next;
  }
  old->gpr[0] = ret; if (rec->code != 0x80000029) old->rip = ip; restore(old, rec);
}
int seh_trace(u64* out, int max, bool here) {
  Context c; capture(&c); Disp d{}; u64 h; int n = 0; if (here && max) out[n++] = c.rip; while (n < max && step(0, &c, &d, h)) if (d.pc != g_retAddr) out[n++] = c.rip; return n;
}
void reg_seh() {
  DEF("RaiseException", seh_raise); DEF("RtlCaptureContext", [](Context* c) { Context t; capture(&t); memcpy(c, &t, sizeof t); });
  DEF("RtlLookupFunctionEntry", [](u64 ip, u64* base, u64) -> u64 { u64 b = 0; const Fn* f = lookup(ip, b); if (f) *base = b; return (u64)f; });
  DEF("RtlVirtualUnwind", [](u32 t, u64 base, u64 ip, u64 f, Context* c, void** data, u64* est, u64) -> u64 { if (!base || !f) return 0; return seh_unwind(t, base, ip, (void*)f, c, data, est); });
  DEF("RtlUnwindEx", unwindEx); DEF("RtlUnwind", [](u64 f, u64 ip, Rec* r, u64 v) { Context c; unwindEx(f, ip, r, v, &c, nullptr); });
  DEF("RtlPcToFileHeader", [](u64 pc, u64* base) -> u64 { const Module* m = mod_at(pc); return *base = m ? Recomp::BASE + m->rva : 0; });
  DEF("RtlCaptureStackBackTrace", [](u32 skip, u32 n, u64* o, u32* hash) -> u16 { u64 t[128]; int k = seh_trace(t, (int)std::min(128u, skip + n), true); u32 h = 0; u16 w = 0; for (int i = (int)skip; i < k; i++) { o[w++] = t[i]; h += (u32)t[i]; } if (hash) *hash = h; return w; });
  DEF("SetUnhandledExceptionFilter", [](u64 f) -> u64 { static u64 o; return std::exchange(o, f); });
  DEF("_CxxThrowException", [](u64 obj, u64 ti) { u64 a[4] = {0x19930520, obj, ti, 0}; const Module* m = mod_at(*(u64*)gself()->c.gpr[4]); a[3] = m ? Recomp::BASE + m->rva : 0; seh_raise(0xE06D7363, 1, 4, a); });
  DEF("__CxxFrameHandler4", []() -> u32 { return 1; }); DEF("__C_specific_handler", []() -> u32 { return 1; });  // SanDLL only: its few handlers never catch anything in this game
}
