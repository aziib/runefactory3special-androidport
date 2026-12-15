// Files, folders and paths. The guest sees two drives: G:\game\ (read only, the player's copy) and S:\ (saves, settings, logs).
#include "win.h"
#include <algorithm>
#include <array>
#include <mutex>
#include <map>

const wc* const EXE_PATH = u"G:\\game\\Rune Factory 3 Special.exe";
static std::u16string g_cwd = u"G:\\game";
std::u16string full_path(const std::u16string& in) {
  std::u16string p = in; for (auto& c : p) if (c == '/') c = '\\';
  if (p.rfind(u"\\\\?\\", 0) == 0 || p.rfind(u"\\\\.\\", 0) == 0) p = p.substr(4);
  if (p.size() >= 2 && p[1] == ':') {} else if (!p.empty() && p[0] == '\\') p = g_cwd.substr(0, 2) + p; else p = g_cwd + u"\\" + p;
  std::vector<std::u16string> v; size_t i = 2; bool tail = p.size() > 2 && p.back() == '\\';
  while (i < p.size()) { size_t j = p.find('\\', i); if (j == p.npos) j = p.size(); std::u16string s = p.substr(i, j - i); i = j + 1; if (s.empty() || s == u".") continue; if (s == u"..") { if (!v.empty()) v.pop_back(); continue; } while (s.size() > 1 && (s.back() == ' ' || s.back() == '.')) s.pop_back(); v.push_back(s); }
  std::u16string r = p.substr(0, 2); if (r[0] >= 'a') r[0] -= 32; for (auto& s : v) r += u"\\" + s; if (v.empty() || tail) r += u"\\"; return r;
}
// Windows ignores the case of names, Android does not: if the exact name is missing, look for one that differs only in case
static std::string fix(const std::string& root, const std::string& rel) {
  Stat s; std::string p = root + rel; if (rel.empty() || os_stat(p.c_str(), s)) return p;
  static std::mutex m; static std::map<std::string, std::map<std::string, std::string>> dirs; std::string cur = root; size_t i = 0;
  while (i < rel.size()) {
    size_t j = rel.find('/', i); if (j == rel.npos) j = rel.size(); std::string n = rel.substr(i, j - i); i = j + 1; if (n.empty()) continue; std::string t = cur + "/" + n;
    if (!os_stat(t.c_str(), s)) {
      auto low = [](std::string x) { for (auto& c : x) if (c >= 'A' && c <= 'Z') c += 32; return x; }; std::lock_guard<std::mutex> l(m); bool game = cur.rfind(cfg.gameDir, 0) == 0;
      auto it = dirs.find(cur); if (it == dirs.end() || !game) { std::vector<std::string> v; std::map<std::string, std::string> d; os_list(cur.c_str(), v); for (auto& x : v) d[low(x)] = x; it = dirs.insert_or_assign(cur, d).first; }
      auto f = it->second.find(low(n)); if (f != it->second.end()) t = cur + "/" + f->second;
    }
    cur = t;
  }
  return cur;
}
std::string host_path(const std::u16string& in) {
  std::u16string p = full_path(in); while (p.size() > 3 && p.back() == '\\') p.pop_back(); std::string s = to8(p); for (auto& c : s) if (c == '\\') c = '/';
  auto low = [](std::string x) { for (auto& c : x) if (c >= 'A' && c <= 'Z') c += 32; return x; };
  if (low(s.substr(0, 7)) == "g:/game" && (s.size() == 7 || s[7] == '/')) return fix(cfg.gameDir, s.substr(7));
  if (s[0] == 'S') return fix(cfg.saveDir, s.size() > 3 ? s.substr(2) : "");
  return "";
}
static bool writable(const std::string& h) { return !h.empty() && h.rfind(cfg.saveDir, 0) == 0; }

void sem_post(Obj* o);
struct File { int fd = -1; std::atomic<u64> pos{0}; bool rd = false, wr = false, over = false, del = false, append = false; std::string path; u64 iocp = 0, key = 0; std::mutex m; };
static File* F(Held& h) { return h && h->kind == O_FILE ? (File*)h->data : nullptr; }
struct Port { std::mutex m; std::vector<std::array<u64, 3>> q; };
static void post(u64 iocp, u64 key, u64 ov, u64 n) { Held p(iocp, O_SEM); if (!p) return; { auto* q = (Port*)p->data; std::lock_guard<std::mutex> l(q->m); q->q.push_back({key, ov, n}); } sem_post(p.o); }

static u64 openFile(const std::u16string& name, u32 access, u32 share, u32 disp, u32 flags) {
  (void)share; std::string h = host_path(name); if (h.empty()) { os_err(E_PATH); return BADH; }
  bool wr = access & (0x40000000 | 2 | 4 | 0x10000000), rd = access & (0x80000000 | 1 | 0x10000000) || !wr; Stat s; bool have = os_stat(h.c_str(), s);
  if (have && s.dir) { if (!(flags & 0x02000000)) { os_err(E_ACCESS); return BADH; } File* f = new File; f->path = h; Obj* o = obj_new(O_FILE); o->data = f; o->drop = [](Obj* o) { delete (File*)o->data; }; os_err(0); return h_new(o); }
  if (disp == 1 && have) { os_err(E_EXISTS); return BADH; } if ((disp == 3 || disp == 5) && !have) { os_err(E_FILE); return BADH; }
  if ((wr || (disp != 3 && !(disp == 4 && have)) || flags & 0x04000000) && !writable(h)) { rlog("not written, outside the save folder: %s", h.c_str()); os_err(E_ACCESS); return BADH; }
  int fd = os_open(h.c_str(), rd, wr, disp == 1 || disp == 2 || disp == 4, disp == 1, disp == 2 || disp == 5); if (fd < 0) return BADH;
  File* f = new File; f->fd = fd; f->rd = rd; f->wr = wr; f->over = flags & 0x40000000; f->del = flags & 0x04000000; f->append = (access & 6) == 4 && !(access & 0x40000000); f->path = h;
  Obj* o = obj_new(O_FILE); o->data = f; o->count = 1; o->manual = true; o->drop = [](Obj* o) { File* f = (File*)o->data; os_close(f->fd); if (f->del) os_unlink(f->path.c_str()); delete f; };
  os_err((disp == 2 || disp == 4) && have ? E_ALREADY : 0); return h_new(o);
}
struct Over { u64 status, n; u64 off; u64 ev; };
// asynchronous requests are carried out at once and reported as finished
static u32 io(u64 h, void* b, u32 n, u32* done, Over* ov, bool wr) {
  if (done) *done = 0; Held o(h); if (o && o->kind == O_OTHER) { if (wr) { std::string s((char*)b, n); while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); if (!s.empty()) rlog("out: %s", s.c_str()); } if (done) *done = wr ? n : 0; return 1; } File* f = F(o); if (!f || f->fd < 0) { os_err(E_BADH); return 0; } if (wr ? !f->wr : !f->rd) { os_err(E_ACCESS); return 0; }
  i64 k; if (ov) k = wr ? os_pwrite(f->fd, b, n, ov->off) : os_pread(f->fd, b, n, ov->off);
  else { std::lock_guard<std::mutex> l(f->m); u64 at = f->append ? os_size(f->fd) : f->pos.load(); k = wr ? os_pwrite(f->fd, b, n, at) : os_pread(f->fd, b, n, at); if (k > 0) f->pos = at + (u64)k; }
  if (k < 0) return 0; if (done) *done = (u32)k;
  if (ov) { ov->n = (u64)k; bool eof = !wr && !k && n; ov->status = eof ? 0xC0000011 : 0; if (ov->ev & ~1ull) { Held e(ov->ev & ~1ull, O_EVENT); if (e) obj_signal(e.o); } if (eof) { os_err(E_EOF); return 0; } if (f->iocp && !(ov->ev & 1)) post(f->iocp, f->key, (u64)ov, (u64)k); }
  return 1;
}

static u32 attrs(const Stat& s, bool ro) { return s.dir ? 0x10 | (ro ? 1 : 0) * 0 : (ro || s.readOnly ? 0x21 : 0x20); }
static u32 getAttr(const std::u16string& n, Stat* out = nullptr) { std::string h = host_path(n); Stat s; if (h.empty() || !os_stat(h.c_str(), s)) { size_t k = h.find_last_of('/'); Stat d; os_err(h.empty() || k == h.npos || !os_stat(h.substr(0, k).c_str(), d) ? E_PATH : E_FILE); return ~0u; } if (out) *out = s; return attrs(s, false); }
static bool match(const wc* p, const wc* s) { for (; *p; p++, s++) { if (*p == '*') { while (*p == '*') p++; if (!*p) return true; for (; *s; s++) if (match(p, s)) return true; return false; } if (!*s || (*p != '?' && wupper(*p) != wupper(*s))) return *p == '.' && !*s && !p[1]; } return !*s; }
struct Find { std::string dir; std::vector<std::string> names; std::u16string pat; size_t at = 0; };
struct FindW { u32 attr, t[6], hi, lo, r0, r1; wc name[260], alt[14]; };
static_assert(sizeof(FindW) == 592, "WIN32_FIND_DATAW");
static bool findStep(Find* f, u8* out, bool wide) {
  while (f->at < f->names.size()) {
    std::string n = f->names[f->at++]; std::u16string w = to16(n); if (!match(f->pat.c_str(), w.c_str())) continue; Stat s; if (n == "." || n == "..") s.dir = true; else if (!os_stat((f->dir + "/" + n).c_str(), s)) continue;
    FindW d{}; d.attr = attrs(s, false); for (int i = 0; i < 3; i++) memcpy(&d.t[i * 2], &s.mtime, 8); d.hi = (u32)(s.size >> 32); d.lo = (u32)s.size;
    if (wide) { size_t k = std::min<size_t>(w.size(), 259); memcpy(d.name, w.data(), k * 2); memcpy(out, &d, sizeof d); } else { memset(out, 0, 320); memcpy(out, &d, 44); strncpy((char*)out + 44, n.c_str(), 259); }
    return true;
  }
  os_err(E_NOMORE); return false;
}
static u64 findFirst(const std::u16string& name, u8* out, bool wide) {
  std::u16string p = full_path(name); size_t k = p.find_last_of('\\'); Find* f = new Find; f->pat = p.substr(k + 1); f->dir = host_path(p.substr(0, k + 1)); if (f->pat == u"*.*") f->pat = u"*"; Stat s;
  if (f->pat.empty() || f->dir.empty() || !os_stat(f->dir.c_str(), s) || !s.dir) { delete f; os_err(E_PATH); return BADH; }
  if (f->pat.find_first_of(u"*?") == p.npos) { std::string h = host_path(p); size_t q = h.find_last_of('/'); if (os_stat(h.c_str(), s)) f->names = {h.substr(q + 1)}; } else { f->names = {".", ".."}; std::vector<std::string> v; os_list(f->dir.c_str(), v); std::sort(v.begin(), v.end()); f->names.insert(f->names.end(), v.begin(), v.end()); }
  if (!findStep(f, out, wide)) { delete f; os_err(E_FILE); return BADH; } Obj* o = obj_new(O_FIND); o->data = f; o->drop = [](Obj* o) { delete (Find*)o->data; }; return h_new(o);
}
static u32 mkdir_(const std::u16string& n) { std::string h = host_path(n); Stat s; if (h.empty()) { os_err(E_PATH); return 0; } if (os_stat(h.c_str(), s)) { os_err(E_ALREADY); return 0; } if (!writable(h)) { os_err(E_ACCESS); return 0; } return os_mkdir(h.c_str()); }
static u32 del_(const std::u16string& n) { std::string h = host_path(n); Stat s; if (h.empty() || !os_stat(h.c_str(), s)) { os_err(E_FILE); return 0; } if (s.dir || !writable(h)) { os_err(E_ACCESS); return 0; } return os_unlink(h.c_str()); }
static u32 move_(const std::u16string& a, const std::u16string& b, u32 fl) {
  std::string x = host_path(a), y = host_path(b); Stat s; if (x.empty() || y.empty() || !os_stat(x.c_str(), s)) { os_err(E_FILE); return 0; } if (!writable(x) || !writable(y)) { os_err(E_ACCESS); return 0; }
  Stat d; if (os_stat(y.c_str(), d) && x != y) { if (!(fl & 1)) { os_err(E_ALREADY); return 0; } if (d.dir) { os_err(E_ACCESS); return 0; } } return os_rename(x.c_str(), y.c_str());
}
static u32 copy_(const std::u16string& a, const std::u16string& b, u32 failIf) {
  std::string x = host_path(a), y = host_path(b); Stat d; if (x.empty() || y.empty()) { os_err(E_PATH); return 0; } if (!writable(y)) { os_err(E_ACCESS); return 0; } if (failIf && os_stat(y.c_str(), d)) { os_err(E_EXISTS); return 0; }
  int f = os_open(x.c_str(), true, false, false, false, false); if (f < 0) return 0; int g = os_open(y.c_str(), false, true, true, false, true); if (g < 0) { os_close(f); return 0; }
  std::vector<u8> t(1 << 20); u64 at = 0; i64 k; bool ok = true; while ((k = os_pread(f, t.data(), t.size(), at)) > 0) { if (os_pwrite(g, t.data(), (size_t)k, at) != k) { ok = false; break; } at += (u64)k; } os_close(f); os_close(g); return ok && k == 0;
}
static u32 put(const std::u16string& s, wc* o, u32 n) { if (n <= s.size()) { if (n && o) o[0] = 0; os_err(E_SMALL); return (u32)s.size() + 1; } memcpy(o, s.c_str(), s.size() * 2 + 2); return (u32)s.size(); }
struct Map { void* p; size_t n; int refs; }; static std::mutex g_mm; static std::map<u64, size_t> g_views;

void reg_file() {
  DEF("CreateFileW", [](const wc* n, u32 a, u32 s, u64, u32 d, u32 f, u64) { u64 h = openFile(n, a, s, d, f); if (cfg.trace) rlog("open %s %x %u -> %llx", to8(n).c_str(), a, d, (unsigned long long)h); return h; });
  DEF("CreateFileA", [](const char* n, u32 a, u32 s, u64, u32 d, u32 f, u64) { return openFile(to16(n), a, s, d, f); });
  DEF("ReadFile", [](u64 h, void* b, u32 n, u32* d, Over* o) { return io(h, b, n, d, o, false); }); DEF("WriteFile", [](u64 h, void* b, u32 n, u32* d, Over* o) { return io(h, b, n, d, o, true); });
  DEF("GetOverlappedResult", [](u64, Over* o, u32* n, u32) -> u32 { *n = (u32)o->n; if (o->status == 0xC0000011) { os_err(E_EOF); return 0; } return 1; }); DEF("CancelIo", [](u64) -> u32 { return 1; });
  DEF("SetFilePointerEx", [](u64 h, i64 d, i64* out, u32 how) -> u32 { Held o(h); File* f = F(o); if (!f) { os_err(E_BADH); return 0; } i64 p = d + (how == 1 ? (i64)f->pos.load() : how == 2 ? (i64)os_size(f->fd) : 0); if (p < 0) { os_err(131); return 0; } f->pos = (u64)p; if (out) *out = p; return 1; });
  DEF("SetFilePointer", [](u64 h, i32 lo, i32* hi, u32 how) -> u32 { Held o(h); File* f = F(o); if (!f) { os_err(E_BADH); return ~0u; } i64 d = hi ? (i64)((u64)(u32)*hi << 32 | (u32)lo) : lo, p = d + (how == 1 ? (i64)f->pos.load() : how == 2 ? (i64)os_size(f->fd) : 0); if (p < 0) { os_err(131); return ~0u; } f->pos = (u64)p; if (hi) *hi = (i32)(p >> 32); os_err(0); return (u32)p; });
  DEF("GetFileSizeEx", [](u64 h, u64* n) -> u32 { Held o(h); File* f = F(o); if (!f || f->fd < 0) { os_err(E_BADH); return 0; } *n = os_size(f->fd); return 1; });
  DEF("GetFileSize", [](u64 h, u32* hi) -> u32 { Held o(h); File* f = F(o); if (!f) { os_err(E_BADH); return ~0u; } u64 n = os_size(f->fd); if (hi) *hi = (u32)(n >> 32); os_err(0); return (u32)n; });
  DEF("SetEndOfFile", [](u64 h) -> u32 { Held o(h); File* f = F(o); if (!f || !f->wr) { os_err(E_ACCESS); return 0; } return os_truncate(f->fd, f->pos); }); DEF("FlushFileBuffers", [](u64 h) -> u32 { Held o(h); File* f = F(o); return f ? os_flush(f->fd) : 1; });
  DEF("GetFileType", [](u64 h) -> u32 { Held o(h); if (!o) { os_err(E_BADH); return 0; } os_err(0); return o->kind == O_FILE ? 1 : 2; });
  DEF("GetFileInformationByHandle", [](u64 h, u32* d) -> u32 { Held o(h); File* f = F(o); Stat s; if (!f || !(f->fd < 0 ? os_stat(f->path.c_str(), s) : os_fstat(f->fd, s))) { os_err(E_BADH); return 0; } d[0] = attrs(s, false); for (int i = 0; i < 3; i++) memcpy(d + 1 + 2 * i, &s.mtime, 8); d[7] = 0x3F3; d[8] = (u32)(s.size >> 32); d[9] = (u32)s.size; d[10] = 1; d[11] = (u32)(s.id >> 32); d[12] = (u32)s.id; return 1; });
  DEF("GetFileInformationByHandleEx", [](u64 h, u32 cls, u8* d, u32 n) -> u32 { Held o(h); File* f = F(o); Stat s; if (!f || !(f->fd < 0 ? os_stat(f->path.c_str(), s) : os_fstat(f->fd, s))) { os_err(E_BADH); return 0; } memset(d, 0, n); if (cls == 0 && n >= 40) { for (int i = 0; i < 4; i++) memcpy(d + 8 * i, &s.mtime, 8); u32 a = attrs(s, false); memcpy(d + 32, &a, 4); return 1; } if (cls == 1 && n >= 24) { memcpy(d, &s.size, 8); memcpy(d + 8, &s.size, 8); d[16] = 1; d[21] = s.dir; return 1; } os_err(E_PARAM); return 0; });
  DEF("SetFileTime", [](u64 h, u64*, u64*, u64* m) -> u32 { Held o(h); File* f = F(o); if (!f) { os_err(E_BADH); return 0; } if (m) os_utime(f->path.c_str(), *m); return 1; });
  DEF("GetFileAttributesW", [](const wc* n) { return getAttr(n); }); DEF("GetFileAttributesA", [](const char* n) { return getAttr(to16(n)); }); DEF("SetFileAttributesW", [](const wc* n, u32) -> u32 { return getAttr(n) != ~0u; });
  DEF("GetFileAttributesExW", [](const wc* n, u32, u32* d) -> u32 { Stat s; u32 a = getAttr(n, &s); if (a == ~0u) return 0; d[0] = a; for (int i = 0; i < 3; i++) memcpy(d + 1 + 2 * i, &s.mtime, 8); d[7] = (u32)(s.size >> 32); d[8] = (u32)s.size; return 1; });
  DEF("FindFirstFileW", [](const wc* n, u8* d) { return findFirst(n, d, true); }); DEF("FindFirstFileExW", [](const wc* n, u32, u8* d, u32, u64, u32) { return findFirst(n, d, true); }); DEF("FindFirstFileExA", [](const char* n, u32, u8* d, u32, u64, u32) { return findFirst(to16(n), d, false); });
  DEF("FindNextFileW", [](u64 h, u8* d) -> u32 { Held o(h, O_FIND); if (!o) { os_err(E_BADH); return 0; } return findStep((Find*)o->data, d, true); }); DEF("FindNextFileA", [](u64 h, u8* d) -> u32 { Held o(h, O_FIND); if (!o) { os_err(E_BADH); return 0; } return findStep((Find*)o->data, d, false); }); DEF("FindClose", [](u64 h) -> u32 { return h_close(h); });
  DEF("CreateDirectoryW", [](const wc* n, u64) { return mkdir_(n); }); DEF("CreateDirectoryA", [](const char* n, u64) { return mkdir_(to16(n)); }); DEF("RemoveDirectoryW", [](const wc* n) -> u32 { std::string h = host_path(n); if (!writable(h) || h == cfg.saveDir) { os_err(E_ACCESS); return 0; } return os_rmdir(h.c_str()); });
  DEF("DeleteFileW", [](const wc* n) { return del_(n); }); DEF("DeleteFileA", [](const char* n) { return del_(to16(n)); }); DEF("CopyFileW", [](const wc* a, const wc* b, u32 f) { return copy_(a, b, f); });
  DEF("MoveFileW", [](const wc* a, const wc* b) { return move_(a, b, 0); }); DEF("MoveFileA", [](const char* a, const char* b) { return move_(to16(a), to16(b), 0); }); DEF("MoveFileExW", [](const wc* a, const wc* b, u32 f) -> u32 { if (!b) { os_err(E_NOTSUP); return 0; } return move_(a, b, f); });
  DEF("ReplaceFileW", [](const wc* to, const wc* from, const wc* bak, u32, u64, u64) -> u32 { if (bak && !move_(to, bak, 1)) return 0; return move_(from, to, 1); });
  DEF("SHFileOperationW", [](u64) -> i32 { rlog("SHFileOperationW is not carried out"); return 0x78; });
  DEF("GetCurrentDirectoryW", [](u32 n, wc* o) { return put(g_cwd, o, n); }); DEF("GetCurrentDirectoryA", [](u32 n, char* o) -> u32 { std::string s = to8(g_cwd); if (n <= s.size()) return (u32)s.size() + 1; strcpy(o, s.c_str()); return (u32)s.size(); }); DEF("SetCurrentDirectoryW", [](const wc* n) -> u32 { std::u16string p = full_path(n); if (p.size() > 3 && p.back() == '\\') p.pop_back(); if (getAttr(p) == ~0u) return 0; g_cwd = p; return 1; });
  DEF("GetFullPathNameW", [](const wc* n, u32 c, wc* o, wc** part) -> u32 { std::u16string p = full_path(n); u32 k = put(p, o, c); if (part && k < c) { size_t q = p.find_last_of('\\'); *part = q + 1 < p.size() ? o + q + 1 : nullptr; } return k; });
  DEF("GetTempPathW", [](u32 n, wc* o) -> u32 { mkdir_(u"S:\\temp"); return put(u"S:\\temp\\", o, n); });
  DEF("GetTempFileNameW", [](const wc* dir, const wc* pre, u32 u, wc* o) -> u32 { static std::atomic<u32> k{(u32)os_filetime()}; for (int i = 0; i < 1000; i++) { u32 id = u ? u : (k++ & 0xffff) | 1; char t[20]; snprintf(t, sizeof t, "%x.tmp", id); std::u16string p = std::u16string(dir) + (dir[wlen(dir) - 1] == '\\' ? u"" : u"\\") + std::u16string(pre ? pre : u"").substr(0, 3) + to16(t); if (!u) { u64 h = openFile(p, 0x40000000, 0, 1, 0); if (h == BADH) { if (os_geterr() == E_EXISTS) continue; return 0; } h_close(h); } memcpy(o, p.c_str(), p.size() * 2 + 2); return id; } return 0; });
  DEF("GetDriveTypeW", [](const wc*) -> u32 { return 3; }); DEF("GetDiskFreeSpaceExW", [](const wc*, u64* a, u64* b, u64* c) -> u32 { if (a) *a = 8ull << 30; if (b) *b = 64ull << 30; if (c) *c = 8ull << 30; return 1; });
  DEF("PathCanonicalizeW", [](wc* o, const wc* i) -> u32 { std::u16string p = full_path(i); if (p.size() >= 260) return 0; memcpy(o, p.c_str(), p.size() * 2 + 2); return 1; });

  DEF("CreateIoCompletionPort", [](u64 file, u64 port, u64 key, u32) -> u64 { if (!port) { Obj* o = obj_new(O_SEM); o->max = 1 << 30; o->data = new Port; o->drop = [](Obj* o) { delete (Port*)o->data; }; port = h_new(o); } if (file != BADH) { Held o(file); File* f = F(o); if (f) { f->iocp = port; f->key = key; } } return port; });
  DEF("GetQueuedCompletionStatus", [](u64 port, u32* n, u64* key, u64* ov, u32 ms) -> u32 { *ov = 0; { Held p(port, O_SEM); if (!p) { os_err(735); return 0; } } if (w_wait(1, &port, false, ms, false)) { os_err(258); return 0; } Held p(port, O_SEM); if (!p) return 0; auto* q = (Port*)p->data; std::lock_guard<std::mutex> l(q->m); if (q->q.empty()) return 0; auto e = q->q.front(); q->q.erase(q->q.begin()); *key = e[0]; *ov = e[1]; *n = (u32)e[2]; return 1; });
  DEF("PostQueuedCompletionStatus", [](u64 port, u32 n, u64 key, u64 ov) -> u32 { post(port, key, ov, n); return 1; });

  // file mappings: read into memory. Good enough for read-only views, the only kind used on real files here
  DEF("CreateFileMappingW", [](u64 h, u64, u32 prot, u32 hi, u32 lo, const wc*) -> u64 {
    u64 n = (u64)hi << 32 | lo; int fd = -1; if (h != BADH) { Held o(h); File* f = F(o); if (!f) { os_err(E_BADH); return 0; } if (prot & 0xC4) rlog("writable file mapping: changes are not written back"); fd = f->fd; if (!n) n = os_size(fd); } if (!n) { os_err(1006); return 0; }
    size_t z = (size_t)(n + 65535) & ~(size_t)65535; void* p = os_vm(nullptr, z, true, 4); if (!p) { os_err(E_MEMORY); return 0; } if (fd >= 0) { u64 at = 0; while (at < n) { i64 k = os_pread(fd, (u8*)p + at, (size_t)std::min<u64>(n - at, 1 << 26), at); if (k <= 0) break; at += (u64)k; } }
    Obj* o = obj_new(O_MAP); o->data = new Map{p, z, 0}; o->drop = [](Obj* o) { Map* m = (Map*)o->data; os_vm_free(m->p, m->n); delete m; }; os_err(0); return h_new(o); });
  DEF("OpenFileMappingW", [](u32, u32, const wc*) -> u64 { os_err(E_FILE); return 0; });
  DEF("MapViewOfFile", [](u64 h, u32, u32 hi, u32 lo, u64) -> u64 { Held o(h, O_MAP); if (!o) { os_err(E_BADH); return 0; } u64 p = (u64)((Map*)o->data)->p + ((u64)hi << 32 | lo); obj_ref(o.o); std::lock_guard<std::mutex> l(g_mm); g_views[p + ((u64)(++((Map*)o->data)->refs) << 56)] = (size_t)o.o; return p; });
  DEF("UnmapViewOfFile", [](u64 p) -> u32 { Obj* o = nullptr; { std::lock_guard<std::mutex> l(g_mm); for (auto it = g_views.begin(); it != g_views.end(); ++it) if ((it->first & 0xFFFFFFFFFFFFFFull) == p) { o = (Obj*)it->second; g_views.erase(it); break; } } if (!o) { os_err(487); return 0; } obj_unref(o); return 1; });
  DEF("CreatePipe", [](u64*, u64*, u64, u32) -> u32 { os_err(E_NOTSUP); return 0; }); DEF("PeekNamedPipe", [](u64, u64, u32, u64, u64, u64) -> u32 { os_err(E_PIPE); return 0; });
}
