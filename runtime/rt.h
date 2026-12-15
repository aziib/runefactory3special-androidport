// Runtime that stands in for Windows underneath the translated game. Shared by the PC test hosts and the Android app.
#pragma once
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t i64; typedef int32_t i32;
#define RF_CTX
struct Ctx {  // guest registers, same layout as in the translator
  u64 gpr[16]; u8 xmm[16][16]; u64 teb, hostSp, imageBase, codeBase, table, hostcall, trap, segBase, seg, stop, poll, hookOn;
};
enum { RAX, RCX, RDX, RBX, RSP_, RBP, RSI, RDI, R8, R9 };
struct Config { std::string gameDir, saveDir; bool trace = false, count = false; };
extern Config cfg;
void rlog(const char* fmt, ...);
[[noreturn]] void fatal(const char* fmt, ...);
typedef std::function<void(Ctx*)> Shim;
std::unordered_map<std::string, Shim>& shims();
// Guest-callable address for a shim; made once per name.
u64 thunk_named(const std::string& name);
u64 thunk_new(const std::string& label, Shim s);
void thunk_reserve(u32 n); void thunk_set(u32 i, const std::string& label, Shim s);
extern "C" void rt_hostcall(Ctx* c, u32 index);
u64 guest_call(u64 va, std::initializer_list<u64> args = {});
u64 rt_caller();  // guest address the running shim was called from
// host layer
u64 host_thunk(u32 index);

// ---- Win64 calling convention glue: plain typed lambdas become shims
template <class T> T getArg(Ctx* c, int i) {
  T v{};
  if constexpr (std::is_floating_point_v<T>) {
    if (i < 4) memcpy(&v, c->xmm[i], sizeof v); else memcpy(&v, (void*)(c->gpr[4] + 8 + 8 * i), sizeof v);
  } else {
    static const int r[4] = {1, 2, 8, 9};
    u64 x = i < 4 ? c->gpr[r[i]] : *(u64*)(c->gpr[4] + 8 + 8 * i);
    v = (T)x;
  }
  return v;
}
template <class R, class... A, size_t... K> void callShim(Ctx* c, R (*f)(A...), std::index_sequence<K...>) {
  if constexpr (std::is_void_v<R>) f(getArg<A>(c, K)...);
  else {
    R r = f(getArg<A>(c, K)...);
    if constexpr (std::is_floating_point_v<R>) { memset(c->xmm[0], 0, 16); memcpy(c->xmm[0], &r, sizeof r); }
    else if constexpr (std::is_pointer_v<R>) c->gpr[0] = (u64)r;
    else if constexpr (std::is_signed_v<R>) c->gpr[0] = sizeof(R) < 8 ? (u64)(u32)(i32)r : (u64)r;
    else c->gpr[0] = (u64)r;
  }
}
template <class R, class... A> Shim mk(R (*f)(A...)) { return [f](Ctx* c) { callShim(c, f, std::index_sequence_for<A...>{}); }; }
#define DEF(name, ...) (shims()[name] = mk(+__VA_ARGS__))
