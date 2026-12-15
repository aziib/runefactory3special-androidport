#include <sys/stat.h>
// Android host: start-up, screen (EGL), sound (AAudio), gamepad, and the calls from Java.
#include "../runtime/guest.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <aaudio/AAudio.h>
#include <algorithm>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <atomic>
#include <condition_variable>
#include "../runtime/second.h"
#include <algorithm>
#include <jni.h>
#include <mutex>
#include <pthread.h>
#include <thread>
#include <unistd.h>
// ---- screen. Java hands windows over as they come and go; the drawing thread changes over between two frames.
static std::mutex g_wm; static std::condition_variable g_wc; static ANativeWindow* g_want; static ANativeWindow* g_have; static u32 g_gen = 1, g_drawn = 0; static std::atomic<bool> g_paused{false};
static EGLDisplay g_dpy; static EGLConfig g_cfg; static EGLContext g_ctx; static EGLSurface g_surf = EGL_NO_SURFACE; static std::atomic<int> g_w{0}, g_h{0}; static std::atomic<float> g_fps{0}, g_peak{0}; std::atomic<int> g_frames{0};
void* glh_proc(const char* n) { return (void*)eglGetProcAddress(n); }
static bool takeWindow(std::unique_lock<std::mutex>& l) {  // waits for a window and makes it the current one
  for (;;) {
    g_wc.wait(l, [] { return g_want != nullptr; }); ANativeWindow* w = g_want; ANativeWindow_acquire(w); g_drawn = g_gen; l.unlock(); EGLint f; eglGetConfigAttrib(g_dpy, g_cfg, EGL_NATIVE_VISUAL_ID, &f); ANativeWindow_setBuffersGeometry(w, 0, 0, f);
    g_surf = eglCreateWindowSurface(g_dpy, g_cfg, w, nullptr); if (g_surf != EGL_NO_SURFACE && eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) { eglSwapInterval(g_dpy, 1); EGLint x = 0, y = 0; eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &x); eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &y); g_w = x; g_h = y; rlog("drawing to a window of %dx%d", x, y); l.lock(); g_have = w; return true; }
    rlog("window cannot be used: %x", eglGetError()); if (g_surf != EGL_NO_SURFACE) { eglDestroySurface(g_dpy, g_surf); g_surf = EGL_NO_SURFACE; } ANativeWindow_release(w); usleep(50000); l.lock();
  }
}
bool glh_open(void*) {
  g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY); EGLint a, b; if (!eglInitialize(g_dpy, &a, &b)) { rlog("eglInitialize: %x", eglGetError()); return false; } eglBindAPI(EGL_OPENGL_ES_API);
  const EGLint c[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0, EGL_DEPTH_SIZE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_NONE}; EGLint n = 0; if (!eglChooseConfig(g_dpy, c, &g_cfg, 1, &n) || !n) { rlog("no EGL format"); return false; }
  const EGLint v[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE}; g_ctx = eglCreateContext(g_dpy, g_cfg, EGL_NO_CONTEXT, v); if (g_ctx == EGL_NO_CONTEXT) { rlog("no OpenGL ES 3.2: %x", eglGetError()); return false; }
  std::unique_lock<std::mutex> l(g_wm); return takeWindow(l);
}
void glh_size(int& w, int& h) { w = g_w; h = g_h; }
static std::string g_listFile; void gfx_list();  // test aid: a file "list" next to the log has the next frame's drawing written down
void glh_swap() {
  static u64 last = os_nanos(), logged = last, longest = 0, prev = last; static int n = 0, m = 0; bool good = eglSwapBuffers(g_dpy, g_surf); int f = ++g_frames; n++; m++; u64 t = os_nanos(); longest = std::max(longest, t - prev); prev = t; if (f == 1) rlog("first frame");
  if (t - last >= 1000000000) { g_fps = n * 1e9f / (float)(t - last); last = t; n = 0; struct stat sb; static time_t was = 0; if (!stat(g_listFile.c_str(), &sb) && sb.st_mtime != was) { was = sb.st_mtime; gfx_list(); } } if (t - logged >= 5000000000) { extern u32 os_repairs(); rlog("frame %d: %.1f fps, longest frame %.0f ms, %u accesses repaired, sound up to %.2f", f, m * 1e9 / (double)(t - logged), longest / 1e6, os_repairs(), g_peak.exchange(0)); logged = t; longest = 0; m = 0; }
  std::unique_lock<std::mutex> l(g_wm); if (good && g_gen == g_drawn && !g_paused) return;
  for (;;) {
    if (g_gen != g_drawn || !good) { if (!good) rlog("swap failed: %x", eglGetError()); eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); eglDestroySurface(g_dpy, g_surf); g_surf = EGL_NO_SURFACE; if (g_have) ANativeWindow_release(g_have); g_have = nullptr; g_wc.notify_all(); takeWindow(l); good = true; continue; }
    if (!g_paused) break; g_wc.wait(l, [] { return !g_paused || g_gen != g_drawn; });
  }
  last = logged = prev = os_nanos(); n = m = 0; longest = 0;
}

// ---- sound
void audio_pull(float* o, int n); static AAudioStream* g_as; static std::mutex g_am; static bool g_soundOn, g_quiet;  // quiet: a file of that name next to the log, for tests
static void openSound() {
  std::lock_guard<std::mutex> l(g_am); if (g_as) { AAudioStream_close(g_as); g_as = nullptr; } AAudioStreamBuilder* b; if (AAudio_createStreamBuilder(&b)) return;
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT); AAudioStreamBuilder_setChannelCount(b, 2); AAudioStreamBuilder_setSampleRate(b, 48000); AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY); AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
  AAudioStreamBuilder_setDataCallback(b, [](AAudioStream*, void*, void* d, int32_t n) -> aaudio_data_callback_result_t { audio_pull((float*)d, n); float k = g_peak; for (int i = 0; i < n * 2; i++) k = std::max(k, std::abs(((float*)d)[i])); g_peak = k; if (g_quiet) memset(d, 0, (size_t)n * 8); return AAUDIO_CALLBACK_RESULT_CONTINUE; }, nullptr);
  AAudioStreamBuilder_setErrorCallback(b, [](AAudioStream*, void*, aaudio_result_t e) { rlog("sound stopped: %s", AAudio_convertResultToText(e)); std::thread(openSound).detach(); }, nullptr);  // headphones or speaker changed
  aaudio_result_t r = AAudioStreamBuilder_openStream(b, &g_as); AAudioStreamBuilder_delete(b); if (r) { rlog("no sound: %s", AAudio_convertResultToText(r)); g_as = nullptr; return; }
  AAudioStream_setBufferSizeInFrames(g_as, std::max(AAudioStream_getFramesPerBurst(g_as) * 4, 960)); if (!g_paused) AAudioStream_requestStart(g_as); rlog("sound: %d Hz, %d frames at a time", AAudioStream_getSampleRate(g_as), AAudioStream_getFramesPerBurst(g_as));
}
void os_audio() { g_soundOn = true; openSound(); }
static void pauseGame(bool p) { { std::lock_guard<std::mutex> l(g_wm); if (g_paused == p) return; g_paused = p; g_wc.notify_all(); } std::lock_guard<std::mutex> l(g_am); if (g_as) p ? AAudioStream_requestPause(g_as) : AAudioStream_requestStart(g_as); }

// ---- gamepad: Java sends the state of the real gamepad (0) and of the buttons on the screen (1), in XInput's terms
struct Pad { u32 b = 0; int a[6] = {}; }; static std::mutex g_pm; static Pad g_pad[2]; static u32 g_pkt = 1, g_tap = 0; static u64 g_tapEnd;  // g_tap: buttons pressed in the last moments; the game only notices what lasts for two of its steps
struct XState { u32 pkt; u16 b; u8 lt, rt; short lx, ly, rx, ry; };
void reg_drive() {
  DEF("XInputGetState", [](u32 i, XState* s) -> u32 { if (i) return 1167; std::lock_guard<std::mutex> l(g_pm); if (g_tap && os_nanos() > g_tapEnd) { g_tap = 0; g_pkt++; } int v[6]; for (int k = 0; k < 6; k++) v[k] = abs(g_pad[1].a[k]) > abs(g_pad[0].a[k]) ? g_pad[1].a[k] : g_pad[0].a[k]; *s = {g_pkt, (u16)(g_pad[0].b | g_pad[1].b | g_tap), (u8)v[4], (u8)v[5], (short)v[0], (short)v[1], (short)v[2], (short)v[3]}; return 0; });
  DEF("XInputSetState", [](u32 i, void*) -> u32 { return i ? 1167 : 0; });
  DEF("XInputGetCapabilities", [](u32 i, u32, u8* c) -> u32 { if (i) return 1167; memset(c, 0xff, 20); c[0] = 1; c[1] = 1; c[2] = 0; c[3] = 0; return 0; });
}

// ---- Java
void os_start(); int host_tso(); extern std::string g_cacheDir;
#define J(R, n) extern "C" JNIEXPORT R JNICALL Java_com_rama_rf3s_GameActivity_##n
void cheat_set(int, int); int cheat_get(int);
extern "C" JNIEXPORT void JNICALL Java_com_rama_rf3s_Cheats_nativeSet(JNIEnv*, jclass, jint id, jint v) { cheat_set(id, v); }
extern "C" JNIEXPORT jint JNICALL Java_com_rama_rf3s_Cheats_nativeGet(JNIEnv*, jclass, jint id) { return cheat_get(id); }
J(void, nativeWindow)(JNIEnv* e, jclass, jobject s) {  // null: the window is about to go away, so wait (a little) until nobody draws to it
  ANativeWindow* n = s ? ANativeWindow_fromSurface(e, s) : nullptr; std::unique_lock<std::mutex> l(g_wm); ANativeWindow* old = g_want; g_want = n; g_gen++; g_wc.notify_all(); if (!n) g_wc.wait_for(l, std::chrono::milliseconds(800), [] { return g_have == nullptr; }); if (old) ANativeWindow_release(old);
}
J(void, nativePad)(JNIEnv*, jclass, jint which, jint b, jint lx, jint ly, jint rx, jint ry, jint lt, jint rt) { std::lock_guard<std::mutex> l(g_pm); Pad& p = g_pad[which & 1]; if (u32 n = (u32)b & ~p.b) { g_tap |= n; g_tapEnd = os_nanos() + 80000000; } p.b = (u32)b; int a[6] = {lx, ly, rx, ry, lt, rt}; memcpy(p.a, a, sizeof a); g_pkt++; }
J(void, nativePause)(JNIEnv*, jclass, jboolean p) { pauseGame(p); }
extern std::atomic<int> g_padType;
J(void, nativeLayout)(JNIEnv*, jclass, jint l) { g_padType = l == 0 ? 10 : l == 2 ? 5 : 3; }  // Steam's numbers for Switch Pro, PS4 and Xbox One: the game picks its button pictures by them
J(jfloat, nativeFps)(JNIEnv*, jclass) { return g_fps; }
J(jint, nativeFrames)(JNIEnv*, jclass) { return g_frames; }
static std::string str(JNIEnv* e, jstring s) { const char* c = e->GetStringUTFChars(s, nullptr); std::string r = c; e->ReleaseStringUTFChars(s, c); return r; }
void win_type(const std::string&); bool win_typing();
J(jboolean, nativeTyping)(JNIEnv*, jclass) { return g_frames > 0 && win_typing(); }
J(void, nativeType)(JNIEnv* e, jclass, jbyteArray t) { std::string s((size_t)e->GetArrayLength(t), 0); e->GetByteArrayRegion(t, 0, (jsize)s.size(), (jbyte*)s.data()); win_type(s); }
static std::string g_bundles;
J(jbyteArray, nativeState)(JNIEnv* e, jclass) { std::string t = second_text(); jbyteArray a = e->NewByteArray((jsize)t.size()); if (a) e->SetByteArrayRegion(a, 0, (jsize)t.size(), (const jbyte*)t.data()); return a; }
bool gfx_grabbed(int, std::vector<u32>&, int&, int&);
// {width, height, left, top, right, bottom of what is drawn, pixels...}; null when there is no such picture
J(jintArray, nativePicture)(JNIEnv* e, jclass, jstring name) {
  int w = 0, h = 0; std::vector<u32> p; std::string n = str(e, name);
  if (!n.compare(0, 6, "quick:")) { if (!gfx_grabbed(atoi(n.c_str() + 6), p, w, h)) return nullptr; } else if (g_bundles.empty() || !second_picture(g_bundles, n, w, h, p)) return nullptr; int r[6] = {w, h, w, h, 0, 0};
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (p[(size_t)y * w + x] >> 24 > 8) { r[2] = std::min(r[2], x); r[3] = std::min(r[3], y); r[4] = std::max(r[4], x + 1); r[5] = std::max(r[5], y + 1); }
  if (r[4] <= r[2]) { r[2] = r[3] = 0; r[4] = w; r[5] = h; }
  jintArray a = e->NewIntArray((jsize)p.size() + 6); if (!a) return nullptr; e->SetIntArrayRegion(a, 0, 6, r); e->SetIntArrayRegion(a, 6, (jsize)p.size(), (const jint*)p.data()); return a;
}
J(void, nativeStart)(JNIEnv* e, jclass, jstring game, jstring save, jstring cache, jstring log) { g_bundles = str(e, game) + "/Rune Factory 3 Special_Data/StreamingAssets/aa/StandaloneWindows64";
  static bool once; if (once) return; once = true; cfg.gameDir = str(e, game); cfg.saveDir = str(e, save); g_cacheDir = str(e, cache); std::string lg = str(e, log), old = lg + ".old"; rename(lg.c_str(), old.c_str()); if (!freopen(lg.c_str(), "w", stderr)) __android_log_print(ANDROID_LOG_WARN, "rf3s", "no log file"); setenv("STAMP", "1", 1); { std::string q = lg.substr(0, lg.rfind('/')) + "/second.txt"; if (!access(q.c_str(), F_OK)) setenv("SECLOG", q.c_str(), 1); }  /* test aid: the second screen's state, when that file exists */ g_listFile = lg.substr(0, lg.rfind('/')) + "/list"; g_quiet = !access((lg.substr(0, lg.rfind('/')) + "/quiet").c_str(), F_OK);
  pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16 << 20); pthread_t t; pthread_create(&t, &a, [](void*) -> void* { os_start(); rlog("memory order level %d", host_tso()); if (!guest_start(cfg.gameDir)) fatal("the game files cannot be read"); os_exit(guest_main()); return nullptr; }, nullptr); pthread_setname_np(t, "game"); pthread_attr_destroy(&a);
}
