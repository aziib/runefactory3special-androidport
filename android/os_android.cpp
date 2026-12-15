// Host services of the Windows layer and of the translated code, Android.
#include "../runtime/guest.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <map>
#include <mutex>
#include <pthread.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
static thread_local GThread* t_me; GThread*& host_tls() { return t_me; }
static int errOf(int e) { switch (e) { case ENOENT: return E_FILE; case ENOTDIR: return E_PATH; case EACCES: case EPERM: case EISDIR: case EROFS: return E_ACCESS; case EEXIST: return E_EXISTS; case ENOTEMPTY: return E_NOTEMPTY; case ENOMEM: return E_MEMORY; case ENOSPC: return 112; case EMFILE: return 4; case EBADF: return E_BADH; case ENAMETOOLONG: return 206; default: return E_PARAM; } }
static bool ok(bool k) { if (!k) os_err((u32)errOf(errno)); return k; }

// ---- small things. The last error lives in the thread block, where translated code reads it directly.
u32 os_tid() { static thread_local u32 t = (u32)gettid(); return t; }
static thread_local u32 t_err; static u32& err() { return t_me ? *(u32*)(t_me->teb + 0x68) : t_err; }
void os_err(u32 e) { err() = e; } u32 os_geterr() { return err(); }
static long futex(void* a, int op, u32 v, const timespec* t) { return syscall(SYS_futex, a, op | FUTEX_PRIVATE_FLAG, v, t, nullptr, 0); }
bool os_wait(std::atomic<u32>* a, u32 e, u32 ms) { timespec t{(time_t)(ms / 1000), (long)(ms % 1000) * 1000000}; return !(futex(a, FUTEX_WAIT, e, ms == ~0u ? nullptr : &t) && errno == ETIMEDOUT); }
void os_wake(std::atomic<u32>* a, bool all) { futex(a, FUTEX_WAKE, all ? INT_MAX : 1, nullptr); }
void os_sleep(u32 ms) { if (!ms) { sched_yield(); return; } timespec t{(time_t)(ms / 1000), (long)(ms % 1000) * 1000000}; while (nanosleep(&t, &t) && errno == EINTR) {} }
void os_yield() { sched_yield(); }
u64 os_nanos() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000 + (u64)t.tv_nsec; }
static u64 winTime(const timespec& t) { return ((u64)t.tv_sec + 11644473600ull) * 10000000 + (u64)t.tv_nsec / 100; }
u64 os_filetime() { timespec t; clock_gettime(CLOCK_REALTIME, &t); return winTime(t); }
int os_bias() { time_t t = time(nullptr); tm l; localtime_r(&t, &l); return -(int)(l.tm_gmtoff / 60); }
int os_cpus() { static int n = (int)std::clamp<long>(sysconf(_SC_NPROCESSORS_CONF), 1, 8); return n; }
u64 os_memory(u64& av) { struct sysinfo s; sysinfo(&s); av = (u64)s.freeram * s.mem_unit; if (FILE* f = fopen("/proc/meminfo", "r")) { char b[128]; while (fgets(b, 128, f)) { unsigned long long k; if (sscanf(b, "MemAvailable: %llu", &k) == 1) av = k << 10; } fclose(f); } return (u64)s.totalram * s.mem_unit; }
void os_random(void* p, size_t n) { arc4random_buf(p, n); }
void os_exit(int c) { rlog("exit %d", c); _exit(c); }

// ---- threads. A thread is either in guest (translated) code or in our own code. Suspending one in our own code only means that it must not go back;
// one in guest code is stopped by a signal, which only acts outside the shared stubs, where all guest registers are in their fixed places.
struct Host { GThread* g; pid_t tid; std::atomic<u32> susp{0}, guest{0}, parked{0}; u64 regs[16]; };
static const int SIG = SIGUSR2; static u8* g_codeAt; static size_t g_codeLen; static const u64 POOL = 1 << 20;  // the last part of the code: repaired accesses (see repair)
static int g_codeFile = -1;  // what the code is mapped from; writing to it changes the running code too

static void enterGuest(Host* h) { for (;;) { h->guest = 1; if (!h->susp.load()) return; h->guest = 0; os_wake(&h->guest, true); u32 s; while ((s = h->susp.load())) os_wait(&h->susp, s, ~0u); } }
static void leaveGuest(Host* h) { h->guest = 0; if (h->susp.load()) os_wake(&h->guest, true); }
static void onStop(int, siginfo_t*, void* u) {
  GThread* g = t_me; if (!g || !g->host) return; Host* h = (Host*)g->host; int e = errno; auto& m = ((ucontext_t*)u)->uc_mcontext; u64 off = m.pc - (u64)g_codeAt;
  if (h->susp.load() && h->guest.load() && off < g_codeLen && off >= g_rec.stubEnd) {
    memcpy(h->regs, m.regs, 128); static const int S[8] = {16, 17, 19, 20, 21, 22, 23, 24}; u64* sp = (u64*)(h->regs[4] & ~7ull) - 8; for (int i = 0; i < 8; i++) sp[i] = m.regs[S[i]];  // values in the middle of an instruction: put where a stack scan sees them
    h->regs[4] = (u64)sp; h->parked = 1; os_wake(&h->parked, true); u32 s; while ((s = h->susp.load())) os_wait(&h->susp, s, ~0u); h->parked = 0;
  }
  errno = e;
}
void host_new(GThread* t, WThread* w) { Host* h = new Host; h->g = t; h->tid = gettid(); t->host = h; w->host = h; }
void host_gone(GThread* t) { ((Host*)t->host)->g = nullptr; }  // the record stays: a late GetThreadContext may still look at it
bool os_suspend(WThread* t) {
  Host* h = (Host*)t->host; if (!h) return true; h->susp++;
  for (int i = 0;; i++) { if (!h->guest.load() || h->parked.load()) return true; if (syscall(SYS_tgkill, getpid(), h->tid, SIG) && errno == ESRCH) return true; os_wait(&h->parked, 0, 1); if (i == 5000) rlog("thread %d does not stop", h->tid); }
}
void os_resume(WThread* t) { Host* h = (Host*)t->host; if (!h) return; if (--h->susp == 0) { os_wake(&h->susp, true); while (h->parked.load()) os_yield(); } }
bool os_context(WThread* t, u8* p) {
  Host* h = (Host*)t->host; if (!h) return false; Context* k = (Context*)p; u32 f = k->flags; memset(k, 0, sizeof *k); k->flags = f; GThread* g = h->g; if (h->parked.load()) memcpy(k->gpr, h->regs, 128); else if (g) memcpy(k->gpr, g->c.gpr, 128); return true;
}
static void* go(void* p) { thread_main((WThread*)p); return nullptr; }
bool os_thread(WThread* t, size_t stack) { pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, std::max<size_t>(2 << 20, stack / 2)); t->stack = stack; pthread_t h; bool k = !pthread_create(&h, &a, go, t); pthread_attr_destroy(&a); if (!k) os_err(E_MEMORY); return k; }

extern "C" void and_hostcall(Ctx* c, u32 i) { Host* h = (Host*)t_me->host; leaveGuest(h); rt_hostcall(c, i); enterGuest(h); }
extern "C" void rt_trap(Ctx* c, u64 va); extern "C" void and_trap(Ctx* c, u64 va) { leaveGuest((Host*)t_me->host); rt_trap(c, va); }
u64 g_hostcallAddr = (u64)and_hostcall, g_trapAddr = (u64)and_trap;
void host_enter(Ctx* c, u64 code) { Host* h = (Host*)t_me->host; enterGuest(h); ((void (*)(Ctx*, u64))(c->codeBase + g_rec.enterOff))(c, code); leaveGuest(h); }
[[noreturn]] void host_resume(Ctx* c, u64 code, u64 sp, u64 lr, Seg*) { enterGuest((Host*)t_me->host); ((void (*)(Ctx*, u64, u64, u64))(c->codeBase + g_rec.resumeOff))(c, code, sp, lr); __builtin_unreachable(); }
bool host_poll() { return false; }
int host_tso() { unsigned long a = getauxval(AT_HWCAP); return a & (1ul << 26) ? 3 : a & (1ul << 15) ? 2 : 1; }  // ILRCPC (ARMv8.4) and LRCPC (ARMv8.3 and the Snapdragon 8xx since 2018)

// ---- memory
static int prot(u32 p) { switch (p & 0xff) { case 1: return PROT_NONE; case 2: case 0x10: case 0x20: return PROT_READ; default: return PROT_READ | PROT_WRITE; } }
static std::mutex g_vm; static std::map<u64, size_t> g_vms;
void* os_vm(void* at, size_t n, bool commit, u32 p) {
  const size_t A = 65536; n = (n + 4095) & ~size_t(4095); u8* r; int f = MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, pr = commit ? prot(p) : PROT_NONE;
  if (at) { r = (u8*)mmap(at, n, pr, f | 0x100000 /* MAP_FIXED_NOREPLACE */, -1, 0); if (r == MAP_FAILED || r != at) { if (r != MAP_FAILED) munmap(r, n); os_err(487); return nullptr; } }
  else { r = (u8*)mmap(nullptr, n + A, PROT_NONE, f, -1, 0); if (r == MAP_FAILED) { os_err(E_MEMORY); return nullptr; } u8* q = (u8*)(((u64)r + A - 1) & ~(u64)(A - 1)); if (q > r) munmap(r, (size_t)(q - r)); if (r + A > q) munmap(q + n, (size_t)(r + A - q)); r = q; if (commit && mprotect(r, n, pr)) { munmap(r, n); os_err(E_MEMORY); return nullptr; } }
  std::lock_guard<std::mutex> l(g_vm); g_vms[(u64)r] = n; return r;
}
bool os_vm_commit(void* p, size_t n, u32 pr) { return ok(!mprotect(p, n, prot(pr))); } bool os_vm_protect(void* p, size_t n, u32 pr) { return ok(!mprotect(p, n, prot(pr))); }
bool os_vm_decommit(void* p, size_t n) { return ok(mmap(p, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) != MAP_FAILED); }
bool os_vm_free(void* p, size_t n) { { std::lock_guard<std::mutex> l(g_vm); auto i = g_vms.find((u64)p); if (i != g_vms.end()) { n = i->second; g_vms.erase(i); } } return ok(!munmap(p, n)); }
bool host_query(u64 a, u64* o) {  // MEMORY_BASIC_INFORMATION for addresses the Windows layer did not hand out itself
  auto put = [&](u64 b, u64 n, u32 state, u32 pr) { memset(o, 0, 48); o[0] = a & ~4095ull; o[1] = state == 0x10000 ? 0 : b; ((u32*)o)[4] = state == 0x10000 ? 0 : 4; o[3] = b + n - o[0]; ((u32*)o)[8] = state; ((u32*)o)[9] = pr; ((u32*)o)[10] = state == 0x10000 ? 0 : 0x20000; return true; };
  { std::lock_guard<std::mutex> l(g_vm); auto i = g_vms.upper_bound(a); if (i != g_vms.begin() && (--i, a < i->first + i->second)) return put(i->first, i->second, 0x1000, 4); } if (a - Recomp::BASE < Recomp::SPAN) return put(Recomp::BASE, Recomp::SPAN, 0x1000, 4);
  FILE* f = fopen("/proc/self/maps", "r"); if (!f) return false; char b[600]; u64 last = 0; while (fgets(b, 600, f)) { unsigned long long s, e; char m[8]; if (sscanf(b, "%llx-%llx %7s", &s, &e, m) != 3) continue; if (a < s) { fclose(f); return put(last, s - last, 0x10000, 1); } if (a < e) { fclose(f); return put(s, e - s, 0x1000, m[0] != 'r' ? 1 : m[1] == 'w' ? 4 : 2); } last = e; } fclose(f); if (a >= 1ull << 47) return false; return put(last, (1ull << 47) - last, 0x10000, 1);
}
static void* place(u64 at, size_t n) { void* p = mmap((void*)at, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (at ? 0x100000 : 0), -1, 0); if (p == MAP_FAILED || (at && (u64)p != at)) fatal("cannot place %zu MB at %llx: %s", n >> 20, (unsigned long long)at, strerror(errno)); return p; }
void* host_image(u64 at, size_t n) { return place(at, n); } void* host_table(size_t n) { return place(0, n); }
u8* host_code_place(const void* s, size_t n) { size_t len = n; n = ((n + 4095) & ~size_t(4095)) + POOL; u8* p = (u8*)place(0, n); memcpy(p, s, len); if (mprotect(p, n, PROT_READ | PROT_EXEC)) fatal("translated code cannot run: %s", strerror(errno)); __builtin___clear_cache((char*)p, (char*)p + n); g_codeAt = p; g_codeLen = n; return p; }

// ---- translated code kept between starts: one file with a header, the code and the address table, mapped so that Android can drop and reload pages
struct Head { u64 magic, key; u32 enter, resume, stubEnd, pad; u64 codeLen, tableLen, done; };
static const u64 THN = Recomp::NTHUNK * 4ull;  // the thunk cells' part of the table follows the modules' part
std::string g_cacheDir; static const u64 MAGIC = 0x32304346'33465200ull; 
bool host_cache(u64 key, u8*& code, u32* table) {
  if (g_cacheDir.empty()) return false; int f = open((g_cacheDir + "/code.bin").c_str(), O_RDWR | O_CLOEXEC); if (f < 0) return false; Head h; bool good = pread(f, &h, sizeof h, 0) == sizeof h && h.magic == MAGIC && h.key == key && h.done == 1; struct stat st; good = good && !fstat(f, &st) && (u64)st.st_size >= 4096 + h.codeLen + h.tableLen + THN;
  if (good) { void* c = mmap(nullptr, h.codeLen, PROT_READ | PROT_EXEC, MAP_PRIVATE, f, 4096); if (c == MAP_FAILED) { rlog("kept code cannot be mapped: %s", strerror(errno)); good = false; } else { if (mmap(table, h.tableLen, PROT_READ, MAP_PRIVATE | MAP_FIXED, f, (off_t)(4096 + h.codeLen)) == MAP_FAILED) fatal("kept table cannot be mapped: %s", strerror(errno)); std::vector<u32> th(Recomp::NTHUNK); if (pread(f, th.data(), THN, (off_t)(4096 + h.codeLen + h.tableLen)) != (ssize_t)THN) fatal("kept table is too short"); for (u32 i = 0; i < Recomp::NTHUNK; i++) table[Recomp::THUNKS + 16 * i] = th[i]; code = (u8*)c; g_codeAt = code; g_codeLen = h.codeLen; g_rec.enterOff = h.enter; g_rec.resumeOff = h.resume; g_rec.stubEnd = h.stubEnd; } }
  if (good) g_codeFile = f; else close(f); return good;
}
void host_cache_save(u64 key, const std::vector<u32>& code, const u32* table, size_t used) {  // used: table entries up to the end of the last module
  if (g_cacheDir.empty()) return; std::string p = g_cacheDir + "/code.bin"; int f = open(p.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600); if (f < 0) return; Head h{MAGIC, key, g_rec.enterOff, g_rec.resumeOff, g_rec.stubEnd, 0, ((code.size() * 4 + 4095) & ~4095ull) + POOL, (used * 4 + 4095) & ~4095ull, 0};
  auto put = [&](const u8* s, u64 n, u64 at, bool holes) { static const u8 Z[65536] = {}; while (n) { size_t k = std::min<u64>(n, 65536); if (!holes || memcmp(s, Z, k)) { ssize_t w = pwrite(f, s, k, (off_t)at); if (w <= 0) return false; k = (size_t)w; } s += k; at += k; n -= k; } return true; };
  std::vector<u32> th(Recomp::NTHUNK); for (u32 i = 0; i < Recomp::NTHUNK; i++) th[i] = table[Recomp::THUNKS + 16 * i];
  bool k = !ftruncate(f, (off_t)(4096 + h.codeLen + h.tableLen + THN)) && put((const u8*)th.data(), THN, 4096 + h.codeLen + h.tableLen, false) && put((const u8*)&h, sizeof h, 0, false) && put((const u8*)code.data(), code.size() * 4, 4096, false) && put((const u8*)table, h.tableLen, 4096 + h.codeLen, true) && !fsync(f); if (k) { h.done = 1; k = put((const u8*)&h, sizeof h, 0, false); } close(f); rlog(k ? "translated code kept for the next start" : "no room to keep the translated code"); if (!k) unlink(p.c_str());
}

// ---- files
int os_open(const char* p, bool rd, bool wr, bool create, bool excl, bool trunc) { int f = open(p, (wr ? rd ? O_RDWR : O_WRONLY : O_RDONLY) | (create ? O_CREAT : 0) | (excl ? O_EXCL | O_CREAT : 0) | (trunc ? O_TRUNC : 0) | O_CLOEXEC, 0664); ok(f >= 0); return f; }
void os_close(int f) { close(f); }
i64 os_pread(int f, void* b, size_t n, u64 at) { size_t k = 0; while (k < n) { ssize_t r = pread(f, (u8*)b + k, n - k, (off_t)(at + k)); if (r < 0 && errno == EINTR) continue; if (r < 0) { ok(false); return k ? (i64)k : -1; } if (!r) break; k += (size_t)r; } return (i64)k; }
i64 os_pwrite(int f, const void* b, size_t n, u64 at) { size_t k = 0; while (k < n) { ssize_t r = pwrite(f, (const u8*)b + k, n - k, (off_t)(at + k)); if (r < 0 && errno == EINTR) continue; if (r <= 0) { ok(false); return -1; } k += (size_t)r; } return (i64)k; }
static void fill(const struct stat& t, Stat& s) { s.dir = S_ISDIR(t.st_mode); s.readOnly = false; s.size = s.dir ? 0 : (u64)t.st_size; s.mtime = winTime(t.st_mtim); s.id = t.st_ino; }
u64 os_size(int f) { struct stat t; return fstat(f, &t) ? 0 : (u64)t.st_size; } bool os_truncate(int f, u64 n) { return ok(!ftruncate(f, (off_t)n)); } bool os_flush(int f) { return ok(!fsync(f)); }
bool os_stat(const char* p, Stat& s) { struct stat t; if (!ok(!stat(p, &t))) return false; fill(t, s); return true; } bool os_fstat(int f, Stat& s) { struct stat t; if (!ok(!fstat(f, &t))) return false; fill(t, s); return true; }
bool os_utime(const char* p, u64 m) { timespec t[2]; t[0] = t[1] = {(time_t)(m / 10000000 - 11644473600ull), (long)(m % 10000000) * 100}; return ok(!utimensat(AT_FDCWD, p, t, 0)); }
bool os_list(const char* p, std::vector<std::string>& v) { DIR* d = opendir(p); if (!ok(d != nullptr)) return false; while (dirent* e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) v.push_back(e->d_name); closedir(d); return true; }
bool os_mkdir(const char* p) { return ok(!mkdir(p, 0775)); } bool os_rmdir(const char* p) { return ok(!rmdir(p)); } bool os_unlink(const char* p) { return ok(!unlink(p)); } bool os_rename(const char* a, const char* b) { return ok(!rename(a, b)); }

// ---- crash reports
static struct sigaction g_old[32];
u32 guest_of(u64 pc) { if (pc - (u64)g_codeAt >= g_codeLen) return 0; u32 off = (u32)(pc - (u64)g_codeAt), best = 0, va = 0; const u32* t = (const u32*)(t_me ? t_me->c.table : 0); if (!t) return 0; for (auto& m : g_rec.mods) for (u32 i = m.textLo; i < m.textHi; i++) if (t[i] <= off && t[i] > best) { best = t[i]; va = i; } return va; }
static std::string name(u32 g) { const Module* m = mod_at(Recomp::BASE + g); char b[96]; snprintf(b, 96, "%s+%x", m ? m->name.c_str() : "?", m ? g - m->rva : g); return b; }
// x86 allows an ordered access at any address; ARM's load-acquire and store-release fault when one crosses 16 bytes. The first fault at such an instruction
// replaces it with a jump to a plain access and a barrier, for good (the repair is kept in the code file).
static bool putCode(u64 off, const u32* w, size_t n) {
  u8* p = g_codeAt + off; bool k; if (g_codeFile >= 0) k = pwrite(g_codeFile, w, n * 4, (off_t)(4096 + off)) == (ssize_t)(n * 4);
  else { u8* a = (u8*)((u64)p & ~4095ull); size_t l = (size_t)(p + n * 4 - a); k = !mprotect(a, l, PROT_READ | PROT_WRITE | PROT_EXEC); if (k) for (size_t i = 0; i < n; i++) __atomic_store_n((u32*)p + i, w[i], __ATOMIC_RELEASE); }
  if (k) __builtin___clear_cache((char*)p, (char*)p + n * 4); return k;
}
static std::atomic<u32> g_fixed{0};
static bool repair(ucontext_t* u) {
  u64 pc = u->uc_mcontext.pc, off = pc - (u64)g_codeAt, pool = g_codeLen - POOL; if (off >= pool) return false; static std::atomic_flag busy; while (busy.test_and_set()) sched_yield();
  u32 i = *(volatile u32*)pc; bool done = (i & 0xfc000000) == 0x14000000; u32 z = i & 0xc0000000, b = i & 0x3fffffff, t = i & 0x3ff, imm = 0; int load = -1;  // a jump: another thread was faster
  if ((b & 0x3fa00c00) == 0x19000000) { load = b >> 22 & 1; imm = i & 0x1ff000; } else if ((b & 0x3ffffc00) == 0x38bfc000 || (b & 0x3ffffc00) == 0x08dffc00) load = 1; else if ((b & 0x3ffffc00) == 0x089ffc00) load = 0;
  if (!done && load >= 0) {
    u32 plain = z | (load ? 0x38400000 : 0x38000000) | imm | t; const u32* P = (const u32*)(g_codeAt + pool); u32 n = *(volatile u32*)P; u64 at = pool + 16 + 12ull * n; i64 d = (i64)(at - off) >> 2;
    if (at + 12 <= g_codeLen && d < 1 << 25) { u32 back = 0x14000000 | ((u32)((i64)(off + 4 - at - 8) >> 2) & 0x3ffffff), w[3] = {load ? plain : 0xd5033bbf, load ? 0xd50339bf : plain, back}, m = n + 1, j = 0x14000000 | (u32)d; done = putCode(at, w, 3) && putCode(pool, &m, 1) && putCode(off, &j, 1); if (done) g_fixed++; }
    else done = putCode(off, &plain, 1);
  }
  busy.clear(); return done;
}
static void onCrash(int s, siginfo_t* i, void* u) {
  if (s == SIGBUS && i->si_code == BUS_ADRALN) { int e = errno; bool k = repair((ucontext_t*)u); errno = e; if (k) return; }
  static std::atomic<int> once{0}; if (once++ == 0) {
    auto& m = ((ucontext_t*)u)->uc_mcontext; u32 g = guest_of(m.pc); rlog("CRASH signal %d code %d address %p instruction %08x pc %llx lr %llx guest %s", s, i->si_code, i->si_addr, g ? *(u32*)m.pc : 0, (unsigned long long)m.pc, (unsigned long long)m.regs[30], g ? name(g).c_str() : "no");
    if (g) { std::string r; for (int k = 0; k < 31; k++) { char b[40]; snprintf(b, 40, " x%d=%llx", k, (unsigned long long)m.regs[k]); r += b; } rlog("%s", r.c_str()); }
    if (t_me) { const u64* sp = (const u64*)(g ? m.regs[4] : t_me->c.gpr[4]); std::string r; int n = 0; if ((u64)sp >= t_me->stack) for (; (u64)sp + 8 <= t_me->stackEnd && n < 16; sp++) if (mod_at(*sp) && guest_code(*sp)) { r += " " + name((u32)(*sp - Recomp::BASE)); n++; } rlog("guest stack%s", r.c_str()); }
  }
  sigaction(s, &g_old[s], nullptr);  // run it again so that Android writes its own report
}
void os_start() {
  for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT}) { struct sigaction a{}; a.sa_sigaction = onCrash; a.sa_flags = SA_SIGINFO | SA_ONSTACK; sigaddset(&a.sa_mask, SIG); sigaction(s, &a, &g_old[s]); }
  struct sigaction a{}; a.sa_sigaction = onStop; a.sa_flags = SA_SIGINFO | SA_RESTART; sigfillset(&a.sa_mask); for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT}) sigdelset(&a.sa_mask, s); sigaction(SIG, &a, nullptr);
  rlimit r; if (!getrlimit(RLIMIT_NOFILE, &r)) { r.rlim_cur = r.rlim_max; setrlimit(RLIMIT_NOFILE, &r); }
}
u32 os_repairs() { return g_fixed; }
