package com.rama.rf3s;

import android.app.Presentation;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;
import android.util.LruCache;
import android.view.Display;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import java.util.HashSet;

/** The bottom screen of the DS version on a second display. */
final class SecondScreen extends Presentation {
    /** The display next to the one the game is on, or null when the device has only one. */
    static Display find(Context c, Display game) {
        DisplayManager m = (DisplayManager) c.getSystemService(Context.DISPLAY_SERVICE);
        int own = game == null ? Display.DEFAULT_DISPLAY : game.getDisplayId();
        for (Display d : m.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) if (d.getDisplayId() != own) return d;
        for (Display d : m.getDisplays()) if (d.getDisplayId() != own && (d.getFlags() & Display.FLAG_PRIVATE) == 0) return d;
        return null;
    }
    private final Panel panel;
    SecondScreen(Context c, Display d) { super(c, d); panel = new Panel(getContext()); }
    @Override protected void onCreate(Bundle b) { super.onCreate(b); setup(getWindow(), panel); setContentView(panel); setCancelable(false); }
    static void setup(android.view.Window w, Panel panel) {
        // The gamepad must keep talking to the game, so this window never takes the input focus; touches still arrive
        w.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON | WindowManager.LayoutParams.FLAG_FULLSCREEN);
        w.getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        panel.setSystemUiVisibility(View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }
    @Override protected void onStart() { super.onStart(); panel.start(); }
    @Override protected void onStop() { panel.stop(); super.onStop(); }

    /** Shows {@link Deck} on an Android canvas and feeds it with what the game reports. */
    static final class Panel extends View implements Deck.Gfx {
        private static final class Art extends Deck.Pic { Bitmap bitmap; }
        private final Handler ui = new Handler(Looper.getMainLooper());
        private final LruCache<String, Art> pics = new LruCache<String, Art>(64 << 20) {
            @Override protected int sizeOf(String k, Art v) { return v.bitmap.getByteCount(); }
        };
        private final HashSet<String> asked = new HashSet<>();
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG | Paint.DITHER_FLAG);
        private final Paint t = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        private final Typeface[] faces = {Typeface.create("sans-serif", Typeface.NORMAL), Typeface.create("sans-serif-medium", Typeface.BOLD)};
        private final RectF r = new RectF();
        private final Rect from = new Rect();
        private final Deck deck = new Deck();
        private HandlerThread thread;
        private Handler work;
        private Canvas c;
        private String state = "";
        private int press = Glyph.START;
        private boolean running, dirty, failed;
        private float fade = 1;  // how visible everything drawn now is
        private final java.util.ArrayDeque<Float> fades = new java.util.ArrayDeque<>();
        private final LruCache<Integer, RadialGradient> glows = new LruCache<>(768);

        Panel(Context c) { super(c); setBackgroundColor(0xff07090f); }

        void start() {
            if (running) return;
            running = true;
            thread = new HandlerThread("second screen"); thread.start();
            work = new Handler(thread.getLooper());
            ui.post(tick);
        }
        void stop() {
            if (!running) return;
            running = false;
            ui.removeCallbacksAndMessages(null);
            release();
            thread.quitSafely();
            asked.clear();
        }
        private final Runnable tick = new Runnable() {
            @Override public void run() {
                if (!running) return;
                String now = new String(GameActivity.nativeState(), java.nio.charset.StandardCharsets.UTF_8);
                if (!now.equals(state)) { state = now; deck.s = Deck.State.read(now); dirty = true; }
                if (dirty || deck.moving()) { dirty = false; invalidate(); }
                ui.postDelayed(this, deck.lively() ? 16 : 33);
            }
        };
        @Override protected void onSizeChanged(int w, int h, int ow, int oh) { dirty = true; }
        @Override protected void onDraw(Canvas canvas) {
            c = canvas;
            int n = canvas.save(); fade = 1; fades.clear();
            try { deck.draw(this, getWidth(), getHeight(), SystemClock.uptimeMillis()); }
            catch (RuntimeException e) { if (!failed) android.util.Log.e("rf3s", "second screen", e); failed = true; }  // the game must go on
            canvas.restoreToCount(n);
        }

        // ---- Deck.Gfx
        @Override public void box(float x, float y, float w, float h, float round, int top, int bottom) {
            top = seen(top); bottom = seen(bottom);
            if (top == bottom) p.setColor(top);
            else { p.setColor(0xff000000); p.setShader(new LinearGradient(0, y, 0, y + h, top, bottom, Shader.TileMode.CLAMP)); }
            p.setStyle(Paint.Style.FILL);
            r.set(x, y, x + w, y + h);
            if (round > 0) c.drawRoundRect(r, round, round, p); else c.drawRect(r, p);
            p.setShader(null);
        }
        @Override public void frame(float x, float y, float w, float h, float round, float thick, int color) {
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(thick); p.setColor(seen(color));
            r.set(x, y, x + w, y + h); c.drawRoundRect(r, round, round, p);
        }
        @Override public void dot(float x, float y, float radius, int color) { p.setStyle(Paint.Style.FILL); p.setColor(seen(color)); c.drawCircle(x, y, radius, p); }
        @Override public void leaf(float x, float y, float w, float h, float turn, int color) {
            p.setStyle(Paint.Style.FILL); p.setColor(seen(color)); c.save(); c.rotate(turn, x, y); r.set(x - w / 2, y - h / 2, x + w / 2, y + h / 2); c.drawOval(r, p); c.restore();
        }
        @Override public void text(String s, float x, float y, float size, boolean bold, int align, int color) {
            t.setTypeface(faces[bold ? 1 : 0]); t.setTextSize(size); t.setColor(seen(color));
            t.setTextAlign(align == 0 ? Paint.Align.LEFT : align == 1 ? Paint.Align.CENTER : Paint.Align.RIGHT);
            c.drawText(s, x, y, t);
        }
        @Override public float width(String s, float size, boolean bold) { t.setTypeface(faces[bold ? 1 : 0]); t.setTextSize(size); return t.measureText(s); }
        @Override public void image(Deck.Pic q, float il, float it, float ir, float ib, float x, float y, float w, float h, float alpha) {
            p.setStyle(Paint.Style.FILL); p.setColor(0xff000000); p.setAlpha(Math.round(255 * Math.max(0, Math.min(1, alpha)) * fade));
            from.set(Math.round(il), Math.round(it), Math.round(ir), Math.round(ib)); r.set(x, y, x + w, y + h); c.drawBitmap(((Art) q).bitmap, from, r, p);
            p.setAlpha(255);
        }
        @Override public void clip(float x, float y, float w, float h) { c.save(); c.clipRect(x, y, x + w, y + h); }
        @Override public void unclip() { c.restore(); }
        @Override public void glow(float x, float y, float rx, float ry, int color) {
            if (color >>> 24 == 0 || rx <= 0 || ry <= 0) return;
            color = seen(color) & 0xfcffffff; int edge = color & 0xffffff; p.setStyle(Paint.Style.FILL); p.setColor(0xff000000);
            RadialGradient q = glows.get(color); if (q == null) glows.put(color, q = new RadialGradient(0, 0, 1, new int[]{color, Math.round((color >>> 24) * 0.42f) << 24 | edge, edge}, new float[]{0, 0.45f, 1}, Shader.TileMode.CLAMP));
            c.save(); c.translate(x, y); c.scale(rx, ry); p.setShader(q); c.drawCircle(0, 0, 1, p); p.setShader(null); c.restore();
        }
        @Override public void push(float dx, float dy, float turn, float scale, float px, float py, float alpha) {
            c.save(); c.translate(dx, dy); if (turn != 0) c.rotate(turn, px, py); if (scale != 1) c.scale(scale, scale, px, py);
            fades.push(fade); fade *= Math.max(0, Math.min(1, alpha));
        }
        @Override public void pop() { c.restore(); fade = fades.pop(); }
        private int seen(int color) { return fade >= 1 ? color : color & 0xffffff | Math.round((color >>> 24) * fade) << 24; }
        @Override public Deck.Pic pic(String name) {
            Art a = pics.get(name);
            if (a == null && running && !name.isEmpty() && asked.add(name)) work.post(() -> {
                int[] d = GameActivity.nativePicture(name);
                if (d == null) { ui.postDelayed(() -> asked.remove(name), 2000); return; }  // the game may still be starting
                Art n = new Art();
                n.w = d[0]; n.h = d[1]; n.l = d[2]; n.t = d[3]; n.r = d[4]; n.b = d[5];
                n.bitmap = Bitmap.createBitmap(d, 6, d[0], d[0], d[1], Bitmap.Config.ARGB_8888);
                n.bitmap.setHasMipMap(true);  // stays smooth when drawn smaller
                ui.post(() -> { pics.put(name, n); asked.remove(name); dirty = true; });
            });
            return a;
        }

        // ---- touch: the plate at the bottom opens the game's menu
        private void hold(boolean down) {
            if (deck.held == down) return;
            deck.held = down; dirty = true; GameActivity g = GameActivity.current; if (down) press = deck.foreign() && g != null ? g.back() : Glyph.START; if (g != null) g.tab(press, down);
        }
        private void release() { hold(false); }
        private static boolean in(float[] b, float x, float y) { return x >= b[0] && x < b[0] + b[2] && y >= b[1] && y < b[1] + b[3]; }
        @Override public boolean onTouchEvent(MotionEvent e) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    if (!deck.usable()) return true;
                    if (in(deck.button, e.getX(), e.getY())) { hold(true); return true; }
                    for (int i = 0; i < 5; i++) if (deck.quickBox[i][2] > 0 && in(deck.quickBox[i], e.getX(), e.getY())) { deck.quickHeld = i; dirty = true; GameActivity g = GameActivity.current; if (g != null) g.quick(i, deck.quickGroup(), deck.quickOpen()); return true; }
                    return true;
                case MotionEvent.ACTION_UP: if (deck.held) performClick(); release(); deck.quickHeld = -1; dirty = true; return true;
                case MotionEvent.ACTION_CANCEL: release(); deck.quickHeld = -1; return true;
                default: return true;
            }
        }
        @Override public boolean performClick() { return super.performClick(); }
    }
}
