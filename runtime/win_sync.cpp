// Handles, waiting, locks, threads, thread-local slots, timers.
#include <cmath>
#include "win.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

// ---- handles: (slot + 1) * 4 + BASE. Reading a slot takes no lock, because the garbage collector looks up handles while other threads are stopped.
static const u64 HB = 0x40000; static const int HN = 65536;
static std::atomic<Obj*> g_h[HN]; static std::mutex g_hm; static std::vector<int> g_hfree; static int g_hn; static std::vector<Obj*> g_pool;
static std::map<std::u16string, Obj*> g_names;
Obj* obj_new(Kind k) {
  Obj* o = nullptr; { std::lock_guard<std::mutex> l(g_hm); if (!g_pool.empty()) { o = g_pool.back(); g_pool.pop_back(); } }
  if (!o) o = new Obj; o->kind = k; o->manual = false; o->count = o->max = 0; o->owner = 0; o->data = nullptr; o->drop = nullptr; o->name.clear(); o->ref = 1; return o;
}
void obj_ref(Obj* o) { o->ref++; }
void obj_unref(Obj* o) {
  if (--o->ref) return;
  if (!o->name.empty()) { std::lock_guard<std::mutex> l(g_hm); auto it = g_names.find(o->name); if (it != g_names.end() && it->second == o) g_names.erase(it); }
  if (o->drop) o->drop(o);
  std::lock_guard<std::mutex> l(g_hm); o->kind = O_NONE; g_pool.push_back(o);
}
u64 h_new(Obj* o) {
  std::lock_guard<std::mutex> l(g_hm); int i; if (!g_hfree.empty()) { i = g_hfree.back(); g_hfree.pop_back(); } else i = g_hn++;
  if (i >= HN) fatal("out of handles"); g_h[i] = o; return HB + (u64)i * 4;
}
Obj* h_get(u64 h, Kind k) {
  if (h == ~1ull) { WThread* t = wself(); if (k && k != O_THREAD) return nullptr; obj_ref(t->obj); return t->obj; }
  if (h < HB || h >= HB + HN * 4 || h & 3) return nullptr; auto& s = g_h[(h - HB) / 4];
  for (;;) {
    Obj* o = s.load(); if (!o) return nullptr; int r = o->ref.load(); if (r <= 0) { if (s.load() != o) continue; return nullptr; }
    if (!o->ref.compare_exchange_weak(r, r + 1)) continue;
    if (s.load() != o) { obj_unref(o); continue; }
    if (k && o->kind != k) { obj_unref(o); return nullptr; } return o;
  }
}
bool h_close(u64 h) {
  if (h < HB || h >= HB + HN * 4 || h & 3) return false; int i = (int)((h - HB) / 4); Obj* o = g_h[i].exchange(nullptr); if (!o) return false;
  { std::lock_guard<std::mutex> l(g_hm); g_hfree.push_back(i); } obj_unref(o); return true;
}

// ---- waiting. One lock guards all object states; each waiting thread sleeps on its own word.
struct Waiter { Obj** o; int n; std::atomic<u32> go{0}; Waiter *next = nullptr, *prev = nullptr; };
static std::mutex g_wm; static Waiter* g_wait;
static void poke(Obj* o) { for (Waiter* w = g_wait; w; w = w->next) for (int i = 0; i < w->n; i++) if (w->o[i] == o) { w->go = 1; os_wake(&w->go, true); break; } }
static bool ready(Obj* o, u32 me) { return o->kind == O_MUTEX ? !o->count || o->owner == me : o->count > 0; }
static void take(Obj* o, u32 me) { if (o->kind == O_MUTEX) { o->owner = me; o->count++; } else if (o->kind == O_SEM) o->count--; else if (o->kind != O_THREAD && !o->manual) o->count = 0; }
void obj_signal(Obj* o) { std::lock_guard<std::mutex> l(g_wm); o->count = 1; poke(o); }
void sem_post(Obj* o) { std::lock_guard<std::mutex> l(g_wm); o->count++; poke(o); }
void obj_reset(Obj* o) { std::lock_guard<std::mutex> l(g_wm); o->count = 0; }
static bool runApc(WThread* t) { std::vector<std::pair<u64, u64>> v; { std::lock_guard<std::mutex> l(g_wm); v.swap(t->apc); } for (auto& a : v) guest_call(a.first, {a.second}); return !v.empty(); }
u32 w_wait_objs(int n, Obj** o, bool all, u32 ms, bool alertable) {
  WThread* t = alertable ? wself() : nullptr; u32 me = os_tid(); u64 end = ms == ~0u ? 0 : os_nanos() + (u64)ms * 1000000;
  if (t && runApc(t)) return 0xC0;
  Obj* list[65]; for (int i = 0; i < n; i++) list[i] = o[i]; if (t) list[n] = t->obj;
  Waiter w; w.o = list; w.n = n + (t ? 1 : 0); std::unique_lock<std::mutex> l(g_wm); bool in = false;
  u32 r = 258;
  for (;;) {
    if (all) { bool k = true; for (int i = 0; i < n && k; i++) k = ready(o[i], me); if (k && n) { for (int i = 0; i < n; i++) take(o[i], me); r = 0; break; } }
    else { int i = 0; while (i < n && !ready(o[i], me)) i++; if (i < n) { take(o[i], me); r = (u32)i; break; } }
    if (t && !t->apc.empty()) { r = 0xC0; break; }
    u32 left = ~0u; if (ms != ~0u) { u64 now = os_nanos(); if (now >= end) break; left = (u32)((end - now + 999999) / 1000000); }
    if (!in) { w.next = g_wait; if (g_wait) g_wait->prev = &w; g_wait = &w; in = true; }
    w.go = 0; l.unlock(); os_wait(&w.go, 0, left); l.lock();
  }
  if (in) { if (w.prev) w.prev->next = w.next; else g_wait = w.next; if (w.next) w.next->prev = w.prev; }
  l.unlock(); if (r == 0xC0) runApc(t); return r;
}
u32 w_wait(int n, const u64* h, bool all, u32 ms, bool al) {
  if (n > 64) { os_err(E_PARAM); return ~0u; } Obj* o[64]; int k = 0; for (; k < n; k++) if (!(o[k] = h_get(h[k]))) break;
  u32 r = ~0u; if (k == n) { for (int i = 0; i < n; i++) if (o[i]->kind == O_FILE) { obj_signal(o[i]); } r = w_wait_objs(n, o, all, ms, al); } else { static int q; if (q++ < 20) rlog("wait on a handle that is not ours: %llx from %llx", (unsigned long long)h[k], (unsigned long long)rt_caller()); os_err(E_BADH); }
  while (k--) obj_unref(o[k]); if (r == 258) os_err(E_TIMEOUT == 0 ? 0 : 0); return r;
}

// ---- named objects
static u64 named(Kind k, const wc* name, void (*init)(Obj*, i64, i64), i64 a, i64 b) {
  std::u16string n = name ? name : u""; os_err(0);
  if (!n.empty()) { Obj* o = nullptr; { std::lock_guard<std::mutex> l(g_hm); auto it = g_names.find(n); if (it != g_names.end() && it->second->ref > 0) { o = it->second; o->ref++; } } if (o) { if (o->kind != k) { obj_unref(o); os_err(E_BADH); return 0; } u64 h = h_new(o); os_err(E_ALREADY); return h; } }
  Obj* o = obj_new(k); init(o, a, b); o->name = n; if (!n.empty()) { std::lock_guard<std::mutex> l(g_hm); g_names[n] = o; } return h_new(o);
}
static u64 mkEvent(const wc* n, bool man, bool set) { return named(O_EVENT, n, [](Obj* o, i64 m, i64 s) { o->manual = m != 0; o->count = s != 0; }, man, set); }
static u64 mkSem(const wc* n, i32 c, i32 m) { return named(O_SEM, n, [](Obj* o, i64 x, i64 y) { o->count = (int)x; o->max = (int)y; }, c, m); }
static u64 mkMutex(const wc* n, bool own) { return named(O_MUTEX, n, [](Obj* o, i64 x, i64) { if (x) { o->count = 1; o->owner = os_tid(); } }, own, 0); }

// ---- locks. Guest memory only: a critical section is 40 bytes, the others 8.
struct Cs { std::atomic<u32> st; u32 owner, depth, spin; };                  // st: 0 free, 1 taken, 2 taken and someone waits
static_assert(sizeof(Cs) <= 40, "critical section");
static void csInit(Cs* c, u32 spin) { memset((void*)c, 0, 40); c->spin = spin; }
static void csEnter(Cs* c) {
  u32 me = os_tid(); if (c->owner == me && c->st) { c->depth++; return; }
  u32 z = 0; if (!c->st.compare_exchange_strong(z, 1, std::memory_order_acquire)) {
    for (int i = 0; i < 100 && z; i++) { z = c->st.load(std::memory_order_relaxed); if (!z && c->st.compare_exchange_strong(z, 1, std::memory_order_acquire)) goto got; }
    while (c->st.exchange(2, std::memory_order_acquire)) os_wait(&c->st, 2, ~0u);
  }
got: c->owner = me; c->depth = 1;
}
static u32 csTry(Cs* c) { u32 me = os_tid(); if (c->owner == me && c->st) { c->depth++; return 1; } u32 z = 0; if (!c->st.compare_exchange_strong(z, 1, std::memory_order_acquire)) return 0; c->owner = me; c->depth = 1; return 1; }
static void csLeave(Cs* c) { if (--c->depth) return; c->owner = 0; if (c->st.exchange(0, std::memory_order_release) == 2) os_wake(&c->st, false); }
struct Srw { std::atomic<u32> st, wait; };                                    // st: readers, or ~0 for a writer
static void srwX(Srw* s) { for (;;) { u32 z = 0; if (s->st.compare_exchange_strong(z, ~0u)) return; s->wait++; if ((z = s->st.load())) os_wait(&s->st, z, 100); s->wait--; } }
static void srwS(Srw* s) { for (;;) { u32 z = s->st.load(); if (z != ~0u) { if (s->st.compare_exchange_strong(z, z + 1)) return; continue; } s->wait++; os_wait(&s->st, z, 100); s->wait--; } }
static void srwRel(Srw* s) { u32 z = s->st.load(); if (z == ~0u) s->st = 0; else if (--s->st) return; if (s->wait.load()) os_wake(&s->st, true); }
static u32 cvWait(std::atomic<u32>* v, Cs* c, u32 ms) { u32 q = v->load(); csLeave(c); bool k = os_wait(v, q, ms) || v->load() != q; csEnter(c); if (!k) os_err(E_TIMEOUT); return k; }

// ---- thread-local slots
static const int TLS = 1088; static std::mutex g_tm; static bool g_tused[TLS]; static u64 g_tcb[TLS];
struct Slots { u64* v = nullptr; }; static thread_local Slots t_slotp; u64* (*tls_place)() = nullptr;  // translated code looks the slots up itself, in its thread block
#define t_slots (*slots())
static Slots* slots() { if (!t_slotp.v) t_slotp.v = tls_place ? tls_place() : (u64*)calloc(TLS, 8); return &t_slotp; }
static u32 tlsAlloc(u64 cb) { std::lock_guard<std::mutex> l(g_tm); for (int i = 1; i < TLS; i++) if (!g_tused[i]) { g_tused[i] = true; g_tcb[i] = cb; t_slots.v[i] = 0; return i; } return ~0u; }
static u32 tlsFree(u32 i) { if (i >= TLS) return 0; std::lock_guard<std::mutex> l(g_tm); g_tused[i] = false; g_tcb[i] = 0; return 1; }
static u64 tlsGet(u32 i) { os_err(0); return i < TLS ? t_slots.v[i] : 0; }
static u32 tlsSet(u32 i, u64 v) { if (i >= TLS) { os_err(E_PARAM); return 0; } t_slots.v[i] = v; return 1; }

// ---- threads
static thread_local WThread* t_me; static std::mutex g_thm; static std::map<u32, WThread*> g_threads;
std::function<void(u32)> thread_hook;  // module entry points: 2 thread starts, 3 thread ends
static WThread* wnew() { WThread* t = new WThread; t->created = os_filetime(); t->obj = obj_new(O_THREAD); t->obj->data = t; return t; }
WThread* wself() { if (t_me) return t_me; WThread* t = wnew(); t->start = 1; t->id = os_tid(); t_me = t; std::lock_guard<std::mutex> l(g_thm); g_threads[t->id] = t; return t; }
struct ThreadEnd { u32 code; };
static void finish(WThread* t, u32 code) {
  for (int i = 1; i < TLS; i++) if (g_tused[i] && g_tcb[i] && t_slots.v[i]) { u64 v = t_slots.v[i]; t_slots.v[i] = 0; guest_call(g_tcb[i], {v}); }
  if (thread_hook) thread_hook(3);
  { std::lock_guard<std::mutex> l(g_thm); g_threads.erase(t->id); } t->code = code; obj_signal(t->obj);
}
void thread_main(WThread* t) {
  t->id = os_tid(); t_me = t; { std::lock_guard<std::mutex> l(g_thm); g_threads[t->id] = t; } t->start.fetch_or(2); os_wake(&t->start, true);
  while (!(t->start.load() & 1)) os_wait(&t->start, t->start.load() & ~1u, 1000);
  if (thread_hook) thread_hook(2);
  u32 code = (u32)guest_call(t->fn, {t->arg}); finish(t, code); obj_unref(t->obj);
}
static u64 mkThread(u64, u64 stack, u64 fn, u64 arg, u32 flags, u32* id) {
  WThread* t = wnew(); t->fn = fn; t->arg = arg; t->start = flags & 4 ? 0 : 1; if (flags & 4) t->suspended = 1; obj_ref(t->obj); u64 h = h_new(t->obj);
  if (!os_thread(t, (size_t)stack)) { h_close(h); obj_unref(t->obj); os_err(E_MEMORY); return 0; }
  while (!(t->start.load() & 2)) os_wait(&t->start, t->start.load() & ~2u, 1000);  // the caller wants the id
  if (id) *id = t->id; return h;
}
static WThread* T(Held& h) { return h && h->kind == O_THREAD ? (WThread*)h->data : nullptr; }

// ---- timers
struct Tq { u64 cb, arg; u32 period; u64 due; bool dead = false, run = false; Obj* obj = nullptr; bool apcNo = false; };
static std::mutex g_qm; static std::condition_variable g_qc; static std::vector<Tq*> g_tq; static std::once_flag g_qo;
static void timerThread() {
  bool started = false; std::unique_lock<std::mutex> l(g_qm);
  for (;;) {
    Tq* f = nullptr; for (auto* t : g_tq) if (!t->dead && t->due && (!f || t->due < f->due)) f = t; u64 now = os_nanos();
    if (!f) { g_qc.wait(l); continue; } if (f->due > now) { g_qc.wait_for(l, std::chrono::nanoseconds(std::min<u64>(f->due - now, 1000000000))); continue; }
    f->due = f->period ? std::max(f->due + (u64)f->period * 1000000, now) : 0;
    if (f->obj) { obj_signal(f->obj); continue; }
    f->run = true; l.unlock(); if (!started) { started = true; wself(); if (thread_hook) thread_hook(2); } guest_call(f->cb, {f->arg, 1}); l.lock(); f->run = false; g_qc.notify_all();
  }
}
static void startTimers() { std::call_once(g_qo, [] { std::thread(timerThread).detach(); }); }
static u32 setTimer(u64 h, i64* due, i32 period) {
  Held o(h, O_TIMER); if (!o) { os_err(E_BADH); return 0; } obj_reset(o.o); startTimers(); std::lock_guard<std::mutex> l(g_qm); Tq* t = (Tq*)o->data;
  u64 in = *due < 0 ? (u64)-*due * 100 : ((u64)*due > os_filetime() ? ((u64)*due - os_filetime()) * 100 : 0); t->due = os_nanos() + in; t->period = (u32)period; g_qc.notify_all(); return 1;
}
static u64 mkTimer(bool man) {
  Obj* o = obj_new(O_TIMER); o->manual = man; Tq* t = new Tq{}; t->obj = o; o->data = t; o->drop = [](Obj* o) { std::lock_guard<std::mutex> l(g_qm); Tq* t = (Tq*)o->data; g_tq.erase(std::find(g_tq.begin(), g_tq.end(), t)); delete t; };
  { std::lock_guard<std::mutex> l(g_qm); g_tq.push_back(t); } return h_new(o);
}
static std::u16string widen(const char* s) { return s ? to16(s) : u""; }

void reg_sync() {
  DEF("CloseHandle", [](u64 h) -> u32 { if (h_close(h)) return 1; if (h != BADH && h != ~1ull && h) rlog("CloseHandle of unknown handle %llx", (unsigned long long)h); os_err(E_BADH); return 0; });
  DEF("DuplicateHandle", [](u64, u64 h, u64, u64* o, u32, u32, u32 opt) -> u32 { if (h == BADH) { *o = BADH; return 1; } Obj* x = h_get(h); if (!x) { os_err(E_BADH); return 0; } *o = h_new(x); if (opt & 1) h_close(h); return 1; });
  DEF("SetHandleInformation", [](u64, u32, u32) -> u32 { return 1; });
  DEF("CreateEventW", [](u64, u32 m, u32 s, const wc* n) { return mkEvent(n, m, s); }); DEF("CreateEventA", [](u64, u32 m, u32 s, const char* n) { return mkEvent(n ? widen(n).c_str() : nullptr, m, s); });
  DEF("CreateEventExW", [](u64, const wc* n, u32 f, u32) { return mkEvent(n, f & 1, f & 2); });
  DEF("OpenEventA", [](u32, u32, const char* n) -> u64 { std::u16string w = widen(n); std::unique_lock<std::mutex> l(g_hm); auto it = g_names.find(w); if (it == g_names.end() || it->second->ref <= 0) { os_err(E_FILE); return 0; } Obj* o = it->second; o->ref++; l.unlock(); return h_new(o); });
  DEF("SetEvent", [](u64 h) -> u32 { Held o(h, O_EVENT); if (!o) { os_err(E_BADH); return 0; } obj_signal(o.o); return 1; });
  DEF("ResetEvent", [](u64 h) -> u32 { Held o(h, O_EVENT); if (!o) { os_err(E_BADH); return 0; } obj_reset(o.o); return 1; });
  DEF("CreateSemaphoreW", [](u64, i32 c, i32 m, const wc* n) { return mkSem(n, c, m); }); DEF("CreateSemaphoreExW", [](u64, i32 c, i32 m, const wc* n, u32, u32) { return mkSem(n, c, m); });
  DEF("ReleaseSemaphore", [](u64 h, i32 n, i32* prev) -> u32 { Held o(h, O_SEM); if (!o) { os_err(E_BADH); return 0; } std::lock_guard<std::mutex> l(g_wm); if (prev) *prev = o->count; if (n <= 0 || o->count > o->max - n) { os_err(298); return 0; } o->count += n; poke(o.o); return 1; });
  DEF("CreateMutexW", [](u64, u32 own, const wc* n) { return mkMutex(n, own); }); DEF("CreateMutexA", [](u64, u32 own, const char* n) { return mkMutex(n ? widen(n).c_str() : nullptr, own); });
  DEF("ReleaseMutex", [](u64 h) -> u32 { Held o(h, O_MUTEX); if (!o) { os_err(E_BADH); return 0; } std::lock_guard<std::mutex> l(g_wm); if (!o->count || o->owner != os_tid()) { os_err(288); return 0; } if (!--o->count) { o->owner = 0; poke(o.o); } return 1; });
  DEF("WaitForSingleObject", [](u64 h, u32 ms) { return w_wait(1, &h, false, ms, false); }); DEF("WaitForSingleObjectEx", [](u64 h, u32 ms, u32 a) { return w_wait(1, &h, false, ms, a); });
  DEF("WaitForMultipleObjects", [](u32 n, u64* h, u32 all, u32 ms) { return w_wait((int)n, h, all, ms, false); }); DEF("WaitForMultipleObjectsEx", [](u32 n, u64* h, u32 all, u32 ms, u32 a) { return w_wait((int)n, h, all, ms, a); });
  DEF("SignalObjectAndWait", [](u64 s, u64 h, u32 ms, u32 a) -> u32 {
    { Held o(s); if (!o) { os_err(E_BADH); return ~0u; } std::lock_guard<std::mutex> l(g_wm); if (o->kind == O_SEM) o->count++; else if (o->kind == O_MUTEX) { if (!--o->count) o->owner = 0; } else o->count = 1; poke(o.o); } return w_wait(1, &h, false, ms, a); });
  DEF("Sleep", [](u32 ms) { if (ms == ~0u) for (;;) os_sleep(1000); if (!ms) os_yield(); else os_sleep(ms); });
  DEF("SleepEx", [](u32 ms, u32 a) -> u32 { if (a) return w_wait_objs(0, nullptr, false, ms, true) == 0xC0 ? 0xC0 : 0; if (!ms) os_yield(); else os_sleep(ms); return 0; });
  DEF("SwitchToThread", []() -> u32 { os_yield(); return 1; });
  DEF("QueueUserAPC", [](u64 fn, u64 th, u64 arg) -> u32 { Held h(th, O_THREAD); WThread* t = T(h); if (!t) { os_err(E_BADH); return 0; } std::lock_guard<std::mutex> l(g_wm); t->apc.push_back({fn, arg}); poke(t->obj); return 1; });

  DEF("InitializeCriticalSection", [](Cs* c) { csInit(c, 0); }); DEF("InitializeCriticalSectionAndSpinCount", [](Cs* c, u32 s) -> u32 { csInit(c, s); return 1; }); DEF("InitializeCriticalSectionEx", [](Cs* c, u32 s, u32) -> u32 { csInit(c, s); return 1; });
  DEF("DeleteCriticalSection", [](Cs* c) { memset((void*)c, 0, 40); }); DEF("EnterCriticalSection", csEnter); DEF("TryEnterCriticalSection", csTry); DEF("LeaveCriticalSection", csLeave);
  DEF("InitializeSRWLock", [](Srw* s) { *(u64*)s = 0; }); DEF("AcquireSRWLockExclusive", srwX); DEF("AcquireSRWLockShared", srwS); DEF("ReleaseSRWLockExclusive", srwRel); DEF("ReleaseSRWLockShared", srwRel);
  shims()["Fmod"] = [](Ctx* c) { double x, y; memcpy(&x, c->xmm[0], 8); memcpy(&y, c->xmm[1], 8); x = fmod(x, y); memcpy(c->xmm[0], &x, 8); };
  shims()["BurstSinCos"] = [](Ctx* c) { float x, r[4] = {}; memcpy(&x, c->xmm[0], 4); r[0] = sinf(x); r[1] = cosf(x); memcpy(c->xmm[0], r, 16); };
  DEF("SrwWake", [](Srw* s) { os_wake(&s->st, true); }); DEF("TryAcquireSRWLockExclusive", [](Srw* s) -> u32 { u32 z = 0; return s->st.compare_exchange_strong(z, ~0u); });
  DEF("InitializeConditionVariable", [](u64* v) { *v = 0; }); DEF("SleepConditionVariableCS", cvWait);
  DEF("SleepConditionVariableSRW", [](std::atomic<u32>* v, Srw* s, u32 ms, u32 f) -> u32 { u32 q = v->load(); srwRel(s); bool k = os_wait(v, q, ms) || v->load() != q; if (f & 1) srwS(s); else srwX(s); if (!k) os_err(E_TIMEOUT); return k; });
  DEF("WakeConditionVariable", [](std::atomic<u32>* v) { ++*v; os_wake(v, false); }); DEF("WakeAllConditionVariable", [](std::atomic<u32>* v) { ++*v; os_wake(v, true); });
  DEF("InitOnceExecuteOnce", [](std::atomic<u64>* o, u64 fn, u64 p, u64* ctx) -> u32 { static std::recursive_mutex m; std::lock_guard<std::recursive_mutex> l(m); u64 c = 0; if (o->load() == 0) { if (!(u32)guest_call(fn, {(u64)o, p, (u64)&c})) return 0; *o = c | 2; } if (ctx) *ctx = o->load() & ~3ull; return 1; });

  // singly linked lists: a short lock per list head instead of the 128 bit exchange
  struct Sl { std::atomic<u32> lock, n; u64* first; };
  DEF("InitializeSListHead", [](u64* h) { h[0] = h[1] = 0; });
  #define SL_LOCK Sl* s = (Sl*)h; while (s->lock.exchange(1, std::memory_order_acquire)) os_yield();
  #define SL_FREE s->lock.store(0, std::memory_order_release);
  DEF("InterlockedPushEntrySList", [](u64* h, u64* e) -> u64 { SL_LOCK u64* f = s->first; *e = (u64)f; s->first = e; s->n++; SL_FREE return (u64)f; });
  DEF("InterlockedPopEntrySList", [](u64* h) -> u64 { SL_LOCK u64* f = s->first; if (f) { s->first = (u64*)*f; s->n--; } SL_FREE return (u64)f; });
  DEF("InterlockedFlushSList", [](u64* h) -> u64 { SL_LOCK u64* f = s->first; s->first = nullptr; s->n = 0; SL_FREE return (u64)f; });
  DEF("QueryDepthSList", [](u64* h) -> u32 { return ((Sl*)h)->n.load() & 0xffff; });

  DEF("TlsAlloc", []() { return tlsAlloc(0); }); DEF("FlsAlloc", [](u64 cb) { return tlsAlloc(cb); }); DEF("TlsFree", tlsFree); DEF("FlsFree", tlsFree); DEF("TlsGetValue", tlsGet); DEF("FlsGetValue", tlsGet); DEF("TlsSetValue", tlsSet); DEF("FlsSetValue", tlsSet);
  DEF("FlsGetValue2", [](u32 i) -> u64 { return i < TLS ? t_slots.v[i] : 0; });

  DEF("CreateThread", mkThread); DEF("GetCurrentThreadId", []() { return os_tid(); }); DEF("GetCurrentThread", []() -> u64 { return ~1ull; }); DEF("GetCurrentProcess", []() -> u64 { return ~0ull; });
  DEF("GetThreadId", [](u64 h) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); return t ? t->id : 0; });
  DEF("ResumeThread", [](u64 h) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); if (!t) { os_err(E_BADH); return ~0u; } int n = t->suspended.load(); if (!n) return 0; if (--t->suspended == 0) { if (!(t->start.load() & 1)) { t->start.fetch_or(1); os_wake(&t->start, true); } else os_resume(t); } return (u32)n; });
  DEF("SuspendThread", [](u64 h) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); if (!t) { os_err(E_BADH); return ~0u; } int n = t->suspended++; if (!n && !os_suspend(t)) { t->suspended--; os_err(E_ACCESS); return ~0u; } return (u32)n; });
  DEF("GetThreadContext", [](u64 h, u8* c) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); if (!t || !os_context(t, c)) { os_err(E_BADH); return 0; } return 1; });
  DEF("OpenThread", [](u32, u32, u32 id) -> u64 { Obj* o; { std::lock_guard<std::mutex> l(g_thm); auto it = g_threads.find(id); if (it == g_threads.end()) { os_err(E_PARAM); return 0; } o = it->second->obj; obj_ref(o); } return h_new(o); });
  DEF("GetExitCodeThread", [](u64 h, u32* c) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); if (!t) { os_err(E_BADH); return 0; } *c = t->code; return 1; });
  DEF("SetThreadPriority", [](u64 h, i32 p) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); if (!t) return 0; t->prio = p; return 1; }); DEF("GetThreadPriority", [](u64 h) -> i32 { Held o(h, O_THREAD); WThread* t = T(o); return t ? t->prio : 0x7fffffff; });
  DEF("SetThreadAffinityMask", [](u64, u64 m) -> u64 { return m; }); DEF("SetThreadDescription", [](u64, const wc*) -> i32 { return 0; });
  DEF("GetThreadTimes", [](u64 h, u64* c, u64* e, u64* k, u64* u) -> u32 { Held o(h, O_THREAD); WThread* t = T(o); if (!t) { os_err(E_BADH); return 0; } *c = t->created; *e = 0; *k = 0; *u = os_nanos() / 100; return 1; });
  DEF("CreateToolhelp32Snapshot", [](u32, u32) -> u64 {
    auto* v = new std::vector<u32>; { std::lock_guard<std::mutex> l(g_thm); for (auto& x : g_threads) v->push_back(x.first); } Obj* o = obj_new(O_OTHER); o->data = v; o->drop = [](Obj* o) { delete (std::vector<u32>*)o->data; }; return h_new(o); });
  static auto next = [](u64 h, u32* e, bool first) -> u32 { Held o(h, O_OTHER); if (!o) return 0; auto& v = *(std::vector<u32>*)o->data; if (first) o->count = 0; if (o->count >= (int)v.size()) { os_err(E_NOMORE); return 0; } e[1] = 0; e[2] = v[o->count++]; e[3] = 4242; e[4] = 8; e[5] = e[6] = 0; return 1; };
  DEF("Thread32First", [](u64 h, u32* e) -> u32 { return next(h, e, true); }); DEF("Thread32Next", [](u64 h, u32* e) -> u32 { return next(h, e, false); });
  DEF("ExitThread", [](u32) { fatal("ExitThread is not supported"); }); DEF("FreeLibraryAndExitThread", [](u64, u32) { fatal("FreeLibraryAndExitThread is not supported"); });

  DEF("CreateTimerQueue", []() -> u64 { return h_new(obj_new(O_OTHER)); });
  DEF("CreateTimerQueueTimer", [](u64* out, u64, u64 cb, u64 arg, u32 due, u32 period, u32) -> u32 { startTimers(); Tq* t = new Tq{}; t->cb = cb; t->arg = arg; t->period = period; t->due = os_nanos() + (u64)due * 1000000 + 1; std::lock_guard<std::mutex> l(g_qm); g_tq.push_back(t); *out = (u64)t; g_qc.notify_all(); return 1; });
  DEF("ChangeTimerQueueTimer", [](u64, Tq* t, u32 due, u32 period) -> u32 { std::lock_guard<std::mutex> l(g_qm); t->period = period; t->due = due == ~0u ? 0 : os_nanos() + (u64)due * 1000000 + 1; g_qc.notify_all(); return 1; });
  DEF("DeleteTimerQueueTimer", [](u64, Tq* t, u64 ev) -> u32 { { std::unique_lock<std::mutex> l(g_qm); t->dead = true; if (ev == BADH) while (t->run) g_qc.wait_for(l, std::chrono::milliseconds(50)); g_tq.erase(std::remove(g_tq.begin(), g_tq.end(), t), g_tq.end()); } if (ev && ev != BADH) { Held o(ev, O_EVENT); if (o) obj_signal(o.o); } return 1; });  // the small block is left: its callback may still be running
  DEF("CreateWaitableTimerA", [](u64, u32 m, const char*) { return mkTimer(m); }); DEF("CreateWaitableTimerExW", [](u64, const wc*, u32 f, u32) { return mkTimer(f & 1); });
  DEF("SetWaitableTimer", [](u64 h, i64* due, i32 per, u64 cb, u64, u32) -> u32 { if (cb) rlog("waitable timer with a callback"); return setTimer(h, due, per); });
  DEF("RegisterWaitForSingleObject", [](u64* out, u64 h, u64 cb, u64 arg, u32 ms, u32 fl) -> u32 {
    struct W { Obj* o; u64 cb, arg; u32 ms, fl; Obj* stop; }; Obj* x = h_get(h); if (!x) { os_err(E_BADH); return 0; } W w{x, cb, arg, ms, fl, obj_new(O_EVENT)}; w.stop->manual = true; obj_ref(w.stop); *out = h_new(w.stop);
    std::thread([w] { if (thread_hook) thread_hook(2); for (;;) { Obj* l[2] = {w.stop, w.o}; u32 r = w_wait_objs(2, l, false, w.ms, false); if (!r) break; guest_call(w.cb, {w.arg, r == 258}); if (w.fl & 8) break; } obj_unref(w.o); obj_unref(w.stop); }).detach(); return 1; });
  DEF("UnregisterWait", [](u64 h) -> u32 { { Held o(h, O_EVENT); if (o) obj_signal(o.o); } return h_close(h); }); DEF("UnregisterWaitEx", [](u64 h, u64 ev) -> u32 { { Held o(h, O_EVENT); if (o) obj_signal(o.o); } if (ev && ev != BADH) { Held o(ev, O_EVENT); if (o) obj_signal(o.o); } return h_close(h); });
}
