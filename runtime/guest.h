// Running the translated modules: image, threads, guest stacks and exceptions. Shared by the Unicorn test host and Android.
#pragma once
#include "win.h"
#include "../recomp/recomp.h"
extern Recomp g_rec;
struct Context {  // Windows CONTEXT
  u64 home[6]; u32 flags, mxcsr; u16 seg[6]; u32 eflags; u64 dr[6]; u64 gpr[16], rip; u8 fhead[32], fst[128], xmm[16][16], frest[96]; u64 vec[52], vcontrol, dbg[5];
};
static_assert(sizeof(Context) == 0x4D0 && offsetof(Context, gpr) == 0x78 && offsetof(Context, xmm) == 0x1A0);
struct Seg {  // one guest_call in progress
  Seg* prev; u64 entryRsp;     // guest rsp right after the return address was pushed
  u64 hostSp, segBase;         // of the code that made the host call this guest_call comes from
  Ctx regs; bool first;        // guest registers at that host call
  Context* cons;               // consolidated unwind: what the frame below this call looks like
};
struct GThread { Ctx c; u8* teb; u64 stack, stackEnd; void* tls[64]; void* host; };
GThread* gself();
void gthread_init(GThread* t, size_t stack); void gthread_free(GThread* t);
extern u64 g_retAddr;          // return address of every guest_call
u64 guest_code(u64 va);        // translated code for a guest address, 0 if there is none
u64 guest_call_ex(Context* cons, u64 va, std::initializer_list<u64> a);
bool guest_start(const std::string& gameDir);   // translate, place the image, set up the main thread
int guest_main();
const Module* mod_at(u64 va);
int seh_trace(u64* out, int max, bool here);     // return addresses of the calling guest code
// host part
void host_enter(Ctx* c, u64 code);
[[noreturn]] void host_resume(Ctx* c, u64 code, u64 sp, u64 lr, Seg* s);
void* host_image(u64 at, size_t n); void* host_table(size_t n); u8* host_code_place(const void* p, size_t n);
GThread*& host_tls();
