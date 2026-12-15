// Windows layer: what the game's DLLs get in place of kernel32 and friends. Portable C++; the few things that differ
// between the PC test host and Android are the os_ functions (pc/os_pc.cpp, android/os_android.cpp).
#pragma once
#include "rt.h"
#include <atomic>
#include <string>
#include <vector>
typedef char16_t wc;

// ---- host services
u32 os_tid();                                                    // id of the calling thread
void os_err(u32 e); u32 os_geterr();                             // last error, per thread
bool os_wait(std::atomic<u32>* a, u32 expect, u32 ms);           // sleep while *a == expect; false on timeout. May wake early
void os_wake(std::atomic<u32>* a, bool all);
void os_sleep(u32 ms);
void os_yield();
u64 os_nanos();                                                  // steady clock
u64 os_filetime();                                               // 100 ns since 1601, UTC
int os_bias();                                                   // minutes to add to local time to get UTC
int os_cpus();
u64 os_memory(u64& avail);                                       // physical memory in bytes
void os_random(void* p, size_t n);
struct WThread;
bool os_thread(WThread* t, size_t stack);                        // starts thread_main(t) on a new host thread
void thread_main(WThread* t);
bool os_suspend(WThread* t); void os_resume(WThread* t); bool os_context(WThread* t, u8* context);
void os_exit(int code);
// memory, whole pages
void* os_vm(void* at, size_t n, bool commit, u32 prot);          // reserve; 64 KB aligned
bool os_vm_commit(void* p, size_t n, u32 prot); bool os_vm_decommit(void* p, size_t n); bool os_vm_free(void* p, size_t n); bool os_vm_protect(void* p, size_t n, u32 prot);
// files. Paths are UTF-8 host paths
struct Stat { u64 size = 0, mtime = 0, id = 0; bool dir = false, readOnly = false; };
int os_open(const char* p, bool rd, bool wr, bool create, bool excl, bool trunc);  // -1 and os_err on failure
void os_close(int f); i64 os_pread(int f, void* b, size_t n, u64 at); i64 os_pwrite(int f, const void* b, size_t n, u64 at);
u64 os_size(int f); bool os_truncate(int f, u64 n); bool os_flush(int f);
bool os_stat(const char* p, Stat& s); bool os_fstat(int f, Stat& s); bool os_utime(const char* p, u64 mtime);
bool os_list(const char* p, std::vector<std::string>& names);
bool os_mkdir(const char* p); bool os_rmdir(const char* p); bool os_unlink(const char* p); bool os_rename(const char* a, const char* b);

// ---- kernel objects. Objects are recycled but never given back to the allocator, so a look-up never touches freed memory.
enum Kind : u8 { O_NONE, O_EVENT, O_SEM, O_MUTEX, O_THREAD, O_TIMER, O_FILE, O_FIND, O_MAP, O_OTHER };
struct Obj {
  std::atomic<int> ref{0}; Kind kind = O_NONE; bool manual = false; std::u16string name;
  int count = 0, max = 0;       // event: 0 or 1. semaphore: count. mutex: depth
  u32 owner = 0;                // mutex
  void* data = nullptr; void (*drop)(Obj*) = nullptr;
};
struct WThread {
  Obj* obj = nullptr; u32 id = 0, code = 259; u64 fn = 0, arg = 0; int prio = 0; bool com = false; void* host = nullptr; size_t stack = 0;
  std::atomic<u32> start{0};    // 0 until resumed
  std::atomic<int> suspended{0};
  std::vector<std::pair<u64, u64>> apc; u64 created = 0;
};
Obj* obj_new(Kind k); void obj_ref(Obj* o); void obj_unref(Obj* o);
u64 h_new(Obj* o);                                               // takes over the reference
Obj* h_get(u64 h, Kind k = O_NONE);                              // adds a reference; null if it is not one of ours
bool h_close(u64 h);
struct Held { Obj* o; Held(u64 h, Kind k = O_NONE) : o(h_get(h, k)) {} ~Held() { if (o) obj_unref(o); } operator bool() const { return o != nullptr; } Obj* operator->() const { return o; } };
WThread* wself();
void obj_signal(Obj* o);                                         // event or timer: set
void obj_reset(Obj* o);
u32 w_wait(int n, const u64* h, bool all, u32 ms, bool alertable);
u32 w_wait_objs(int n, Obj** o, bool all, u32 ms, bool alertable);
enum { E_FILE = 2, E_PATH = 3, E_ACCESS = 5, E_BADH = 6, E_MEMORY = 8, E_NOMORE = 18, E_SHARING = 32, E_EOF = 38, E_NOTSUP = 50, E_EXISTS = 80, E_PARAM = 87, E_PIPE = 109, E_SMALL = 122, E_NAME = 123, E_NOPROC = 127, E_NOTEMPTY = 145, E_ALREADY = 183, E_MORE = 234, E_TIMEOUT = 1460, E_IOPENDING = 997, E_NOTFOUND = 1168 };
static const u64 BADH = ~0ull;

// ---- text
bool win_typing(); void win_type(const std::string& t);
std::u16string to16(const std::string& s); std::string to8(const wc* s, int n = -1); inline std::string to8(const std::u16string& s) { return to8(s.data(), (int)s.size()); }
size_t wlen(const wc* s);
wc wupper(wc c); wc wlower(wc c);
// guest path -> host path. Game files sit under G:\game\, everything the game writes under S:
std::string host_path(const std::u16string& p); std::u16string full_path(const std::u16string& p);
extern const wc* const EXE_PATH;
void reg_sync(); void reg_file(); void reg_misc();
void* w_alloc(size_t n); void w_free(void* p);                   // HeapAlloc's allocator, also LocalAlloc and CoTaskMem
