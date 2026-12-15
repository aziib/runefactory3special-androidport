package com.rama.rf3s;

import android.app.Activity;
import android.app.ActivityOptions;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Typeface;
import android.hardware.display.DisplayManager;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.io.File;
import java.util.Arrays;

public final class GameActivity extends Activity implements SurfaceHolder.Callback, InputManager.InputDeviceListener, TouchPad.Listener {
    static { System.loadLibrary("main"); }
    static native void nativeStart(String game, String save, String cache, String log);
    static native void nativeWindow(android.view.Surface s);
    static native void nativePad(int which, int buttons, int lx, int ly, int rx, int ry, int lt, int rt);
    static native void nativePause(boolean paused);
    static native void nativeLayout(int style);
    static native float nativeFps();
    static native int nativeFrames();
    /** What the second screen has to show, see {@link Deck.State} */
    static native byte[] nativeState();
    /** {width, height, left, top, right, bottom of what is drawn, pixels...} or null */
    static native int[] nativePicture(String name);
    /** True while one of the game's text fields is active */
    static native boolean nativeTyping();
    /** Replaces what stands in the game's name field */
    static native void nativeType(byte[] utf8);
    static GameActivity current;

    private Settings set;
    private TouchPad pad;
    private View menu;
    private TextView fps;
    private SecondScreen second;
    private boolean started;
    private final int[] touch = new int[5];  // what the on-screen buttons hold down
    private int tabs;                        // what the second screen holds down
    private SurfaceView screen;
    private TextView wait;
    private boolean typing;
    private int keys, hat;                   // what the gamepad holds down
    private final int[] axes = new int[6];
    private final Handler ui = new Handler(Looper.getMainLooper());

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        set = new Settings(this);
        current = this;
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xff000000);
        screen = new SurfaceView(this);
        screen.setFocusable(true); screen.setFocusableInTouchMode(true); screen.setDefaultFocusHighlightEnabled(false);
        screen.getHolder().addCallback(this);
        root.addView(screen, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        wait = Ui.text(this, "Starting the game.\nThe first start prepares the game for this device and takes longer.", 18, 0xffd8cfc8);
        wait.setGravity(Gravity.CENTER);
        root.addView(wait, new FrameLayout.LayoutParams(-1, -1));
        pad = new TouchPad(this, this);
        pad.setStyle(set.pad());
        pad.setAlpha(set.opacity() / 100f);
        root.addView(pad, new FrameLayout.LayoutParams(-1, -1));
        fps = Ui.text(this, "", 14, 0xffffffff);
        fps.setShadowLayer(4, 0, 0, 0xff000000); fps.setTypeface(Typeface.MONOSPACE);
        fps.setPadding(Ui.dp(this, 8), Ui.dp(this, 4), 0, 0);
        root.addView(fps, new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.START));
        setContentView(root);
        root.setOnSystemUiVisibilityChangeListener(v -> hideBars());
        ((InputManager) getSystemService(INPUT_SERVICE)).registerInputDeviceListener(this, ui);
        ((DisplayManager) getSystemService(DISPLAY_SERVICE)).registerDisplayListener(displays, ui);
        showPad();
        nativeLayout(set.pad());
        File ext = getExternalFilesDir(null), save = new File(ext, "save");
        save.mkdirs();
        set.bindings(this);
        Cheats.start(set);
        nativeStart(set.game(), save.getPath(), getFilesDir().getPath(), new File(ext, "log.txt").getPath());
        ui.postDelayed(tick, 500);
    }
    /** The PC game takes names from the keyboard, so Android's own keyboard stands in for it */
    private boolean naming;  // Android may put its keyboard on the second display, so that one is left free meanwhile
    private void askName() {
        naming = true; showSecond();
        android.widget.EditText e = new android.widget.EditText(this);
        e.setSingleLine(true); e.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(8)});
        e.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_FLAG_CAP_WORDS | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        android.app.AlertDialog d = new android.app.AlertDialog.Builder(this).setTitle("Name, up to 8 letters").setView(e).setNegativeButton("Cancel", null)
            .setPositiveButton("OK", (x, w) -> { String t = e.getText().toString().trim(); if (!t.isEmpty()) nativeType(t.getBytes(java.nio.charset.StandardCharsets.UTF_8)); }).create();
        d.getWindow().setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
        d.setOnDismissListener(x -> {  // the game's field is left with A
            hideBars(); screen.requestFocus(); naming = false; showSecond();
            ui.postDelayed(() -> tab(set.pad() == Glyph.NINTENDO ? Glyph.B : Glyph.A, true), 500); ui.postDelayed(() -> tab(set.pad() == Glyph.NINTENDO ? Glyph.B : Glyph.A, false), 650);
        });
        d.show(); e.requestFocus();
    }
    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }
    @Override public void onWindowFocusChanged(boolean f) { super.onWindowFocusChanged(f); if (f) hideBars(); }
    @Override public void surfaceCreated(SurfaceHolder h) { }
    @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hh) { nativeWindow(h.getSurface()); }
    @Override public void surfaceDestroyed(SurfaceHolder h) { nativeWindow(null); }
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (wait.getVisibility() == View.VISIBLE && nativeFrames() > 0) wait.setVisibility(View.GONE);
            boolean t = nativeTyping();
            if (t && !typing && menu == null) askName();
            typing = t;
            fps.setVisibility(set.get("fps", "off").equals("on") ? View.VISIBLE : View.GONE);
            fps.setText(String.format("%.0f fps", nativeFps()));
            ui.postDelayed(this, 500);
        }
    };
    // ---- second screen
    private final DisplayManager.DisplayListener displays = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { showSecond(); }
        @Override public void onDisplayRemoved(int id) {
            if (second != null && second.getDisplay().getDisplayId() == id) { second.dismiss(); second = null; }
            showSecond();
        }
        @Override public void onDisplayChanged(int id) { }
    };
    private void showSecond() {
        if (!started || !set.second() || naming) {
            if (second != null) { second.dismiss(); second = null; }
            SecondActivity.close();
            return;
        }
        if (second != null || SecondActivity.open()) return;
        Display d = SecondScreen.find(this, getWindowManager().getDefaultDisplay());
        if (d == null) return;
        try {
            SecondScreen s = new SecondScreen(this, d);
            s.show();
            second = s;
        } catch (RuntimeException e) {  // some devices only let whole activities onto their second display
            Log.w("rf3s", "presentation refused, using an activity", e);
            try {
                startActivity(new Intent(this, SecondActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION),
                    ActivityOptions.makeBasic().setLaunchDisplayId(d.getDisplayId()).toBundle());
            } catch (RuntimeException x) { Log.w("rf3s", "no second screen", x); }
        }
    }
    /** the button that goes back in the game */
    int back() { return set.gameButton(this, "South", set.pad() == Glyph.NINTENDO ? Glyph.A : Glyph.B); }
    /** A short press of a game button, after a wait */
    private void press(int button, long after) { ui.postDelayed(() -> tab(button, true), after); ui.postDelayed(() -> tab(button, false), after + 90); }
    private long quickUsed; private boolean quickMine;
    /** The quick buttons of the second screen: 0 up, 1 down, 2 left, 3 right, 4 use. They open the game's quick bar (L1) when it is closed */
    void quick(int what, int group, boolean open) {
        long wait = 0; if (!open) { press(Glyph.L1, 0); wait = 420; quickMine = true; }
        int[] dir = {Glyph.UP, Glyph.DOWN, Glyph.LEFT, Glyph.RIGHT};
        if (what < 4) press(dir[what], wait);
        else {
            long now = android.os.SystemClock.uptimeMillis(); quickMine = false;
            ui.postDelayed(() -> quickUse(8), Math.max(wait, quickUsed + 350 - now));  // an arrow just before this one has to arrive first
        }
        long at = quickUsed = android.os.SystemClock.uptimeMillis();
        if (what < 4) ui.postDelayed(() -> { if (quickUsed == at && quickMine && Deck.current != null && Deck.current.quickOpen()) { quickMine = false; press(Glyph.L1, 0); } }, 2600);  // put away again when nothing more comes
    }
    /** Equips a tool or weapon, sets an ability, holds an item: by the group the game shows at this moment */
    private void quickUse(int tries) {
        int group = -1;
        for (String l : new String(nativeState(), java.nio.charset.StandardCharsets.UTF_8).split("\n"))
            if (l.startsWith("quick open ")) try { group = Integer.parseInt(l.split(" ")[2]); } catch (RuntimeException ignored) { }
        boolean nin = set.pad() == Glyph.NINTENDO;
        if (group == 0) press(back(), 0);
        else if (group == 1) press(nin ? set.gameButton(this, "North", Glyph.Y) : set.gameButton(this, "West", Glyph.X), 0);
        else if (group == 2) press(set.gameButton(this, "East", nin ? Glyph.B : Glyph.A), 0);
        else if (tries > 0) ui.postDelayed(() -> quickUse(tries - 1), 100);  // the bar is not open yet
    }
    void tab(int button, boolean down) {
        tabs = down ? tabs | button : tabs & ~button;
        sendTouch();
    }
    private void sendTouch() { nativePad(1, touch[0] | tabs, touch[1], touch[2], 0, 0, touch[3], touch[4]); }
    @Override protected void onStart() { super.onStart(); started = true; paused(); showSecond(); }
    @Override protected void onStop() { started = false; paused(); showSecond(); super.onStop(); }
    private void paused() { nativePause(!started || menu != null); }

    @Override protected void onDestroy() {
        ((DisplayManager) getSystemService(DISPLAY_SERVICE)).unregisterDisplayListener(displays);
        ui.removeCallbacksAndMessages(null);
        ((InputManager) getSystemService(INPUT_SERVICE)).unregisterInputDeviceListener(this);
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());  // the next start needs a fresh process
        super.onDestroy();
    }

    // ---- touch buttons: shown only while no gamepad is connected, unless chosen otherwise
    static boolean gamepadConnected() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual() || !d.supportsSource(InputDevice.SOURCE_GAMEPAD)) continue;
            boolean[] has = d.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B);
            if (has[0] && has[1]) return true;
        }
        return false;
    }
    private void showPad() {
        boolean on = set.touch().equals("on") || (set.touch().equals("auto") && !gamepadConnected());
        if (!on && pad.getVisibility() == View.VISIBLE) pad.release();
        pad.setVisibility(on ? View.VISIBLE : View.GONE);  // stays visible behind the menu, to see the opacity
    }
    @Override public void onInputDeviceAdded(int id) { showPad(); }
    @Override public void onInputDeviceRemoved(int id) { showPad(); }
    @Override public void onInputDeviceChanged(int id) { showPad(); }
    @Override public void padState(int b, int lx, int ly, int lt, int rt) { int[] t = {b, lx, ly, lt, rt}; System.arraycopy(t, 0, touch, 0, 5); sendTouch(); }
    @Override public void padMenu() { openMenu(); }

    // ---- gamepad. Android names the buttons by their place as on an Xbox gamepad: "A" is the bottom one, also where B is printed on it.
    private int bit(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_A: return Glyph.A;
            case KeyEvent.KEYCODE_BUTTON_B: return Glyph.B;
            case KeyEvent.KEYCODE_BUTTON_X: return Glyph.X;
            case KeyEvent.KEYCODE_BUTTON_Y: return Glyph.Y;
            case KeyEvent.KEYCODE_BUTTON_L1: return Glyph.L1;
            case KeyEvent.KEYCODE_BUTTON_R1: return Glyph.R1;
            case KeyEvent.KEYCODE_BUTTON_L2: return Glyph.L2;
            case KeyEvent.KEYCODE_BUTTON_R2: return Glyph.R2;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return Glyph.L3;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return Glyph.R3;
            case KeyEvent.KEYCODE_BUTTON_START: return Glyph.START;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return Glyph.SELECT;
            case KeyEvent.KEYCODE_DPAD_UP: return Glyph.UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return Glyph.DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return Glyph.LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return Glyph.RIGHT;
            default: return 0;
        }
    }
    private void sendPad() {
        nativePad(0, (keys | hat) & 0xffff, axes[0], axes[1], axes[2], axes[3], (keys & Glyph.L2) != 0 ? 255 : axes[4], (keys & Glyph.R2) != 0 ? 255 : axes[5]);
    }
    private static int stick(MotionEvent e, int axis) { return Math.round(Math.max(-1, Math.min(1, e.getAxisValue(axis))) * 32767); }
    private static int trigger(MotionEvent e, int a, int b) { return Math.round(Math.max(0, Math.min(1, Math.max(e.getAxisValue(a), e.getAxisValue(b)))) * 255); }
    private void letGo() { keys = hat = 0; Arrays.fill(axes, 0); sendPad(); pad.release(); }

    // ---- Android Back opens the menu
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        boolean back = e.getKeyCode() == KeyEvent.KEYCODE_BACK && (e.getFlags() & KeyEvent.FLAG_FALLBACK) == 0;
        if (menu != null) {
            if (back || e.getKeyCode() == set.noKey()) {
                if (e.getAction() == KeyEvent.ACTION_UP) { if (menuBack != null) menuBack.run(); else closeMenu(); }
                return true;
            }
            if (e.getKeyCode() == set.yesKey()) e = new KeyEvent(e.getAction(), KeyEvent.KEYCODE_DPAD_CENTER);
            return getWindow().superDispatchKeyEvent(e);
        }
        if (back) {
            if (e.getAction() == KeyEvent.ACTION_UP) openMenu();
            return true;
        }
        int k = bit(e.getKeyCode());
        if (k != 0) {
            if (e.getAction() == KeyEvent.ACTION_DOWN) keys |= k; else keys &= ~k;
            sendPad();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (menu != null || !e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.getAction() != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(e);
        axes[0] = stick(e, MotionEvent.AXIS_X); axes[1] = -stick(e, MotionEvent.AXIS_Y); axes[2] = stick(e, MotionEvent.AXIS_Z); axes[3] = -stick(e, MotionEvent.AXIS_RZ);
        axes[4] = trigger(e, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_BRAKE); axes[5] = trigger(e, MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_GAS);
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        hat = (x < -0.5f ? Glyph.LEFT : x > 0.5f ? Glyph.RIGHT : 0) | (y < -0.5f ? Glyph.UP : y > 0.5f ? Glyph.DOWN : 0);
        sendPad();
        return true;
    }
    @Override public void onBackPressed() { if (menuBack != null) menuBack.run(); else if (menu != null) closeMenu(); else openMenu(); }

    private void openMenu() {
        if (menu != null || pad == null) return;
        FrameLayout dim = new FrameLayout(this);
        dim.setBackgroundColor(0xb0000000); dim.setClickable(true);
        ScrollView sc = new ScrollView(this);
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        int p = Ui.dp(this, 24);
        l.setPadding(p, p, p, p);
        l.addView(Ui.text(this, "Game paused", 22, Ui.TEXT));
        View first = Ui.button(this, "Resume", true, v -> closeMenu());
        l.addView(first);
        choice(l, "Button layout", "layout", new String[]{"xbox", "nintendo", "ps"}, new String[]{"Xbox", "Nintendo", "PlayStation"});
        choice(l, "Touch buttons", "touch", new String[]{"auto", "on", "off"}, new String[]{"Only without a gamepad", "Always", "Never"});
        opacity(l, dim);
        choice(l, "Second screen", "second", new String[]{"on", "off"}, new String[]{"On", "Off"});
        choice(l, "Show frame rate", "fps", new String[]{"off", "on"}, new String[]{"Off", "On"});
        Button cheats = Ui.button(this, "Cheats", false, null);
        cheats.setOnClickListener(v -> cheatPage(sc, l, cheats));
        l.addView(cheats);
        l.addView(Ui.button(this, "Quit game (save first)", false, v -> finish()));
        sc.addView(l); sc.setBackgroundColor(0xff1a151c);
        dim.addView(sc, new FrameLayout.LayoutParams(Ui.dp(this, 420), -1, Gravity.END));
        addContentView(dim, new FrameLayout.LayoutParams(-1, -1));
        menu = dim;
        letGo();
        paused();
        showPad();
        first.requestFocus();
    }
    private Runnable menuBack;  // set while the Cheats page is open: back to the menu
    private void cheatPage(ScrollView sc, View main, View from) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        int p = Ui.dp(this, 24);
        l.setPadding(p, p, p, p);
        l.addView(Ui.text(this, "Cheats", 22, Ui.TEXT));
        menuBack = () -> { menuBack = null; sc.removeAllViews(); sc.addView(main); sc.post(() -> sc.scrollTo(0, from.getTop())); from.requestFocus(); };
        View back = Ui.button(this, "Back to the menu", true, v -> menuBack.run());
        l.addView(back);
        Cheats.fill(this, l, null);
        sc.removeAllViews(); sc.addView(l); sc.scrollTo(0, 0);
        back.requestFocus();
    }
    private void choice(LinearLayout l, String name, String key, String[] vals, String[] names) {
        Button b = Ui.button(this, "", false, null);
        b.setText(name + ": " + names[Math.max(0, Arrays.asList(vals).indexOf(set.get(key, vals[0])))]);
        b.setOnClickListener(v -> {
            int i = (Arrays.asList(vals).indexOf(set.get(key, vals[0])) + 1) % vals.length;
            set.set(key, vals[i]);
            b.setText(name + ": " + names[i]);
            nativeLayout(set.pad());
            pad.setStyle(set.pad());
            showPad();
            showSecond();
        });
        l.addView(b);
    }
    private void opacity(LinearLayout l, View dim) {
        TextView t = Ui.text(this, "Touch button opacity: " + set.opacity() + "%", 16, Ui.TEXT);
        t.setPadding(Ui.dp(this, 18), Ui.dp(this, 14), 0, 0);
        SeekBar s = new SeekBar(this);
        s.setMax(18); s.setProgress(set.opacity() / 5 - 2); s.setKeyProgressIncrement(1);  // 10% to 100% in steps of 5
        s.setPadding(Ui.dp(this, 24), Ui.dp(this, 12), Ui.dp(this, 24), Ui.dp(this, 12));
        s.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int v, boolean user) {
                int o = 10 + v * 5;
                t.setText("Touch button opacity: " + o + "%");
                pad.setAlpha(o / 100f);
                dim.setBackgroundColor(0x30000000);  // show the buttons as they will look
                if (user) set.set("opacity", "" + o);
            }
            @Override public void onStartTrackingTouch(SeekBar b) { }
            @Override public void onStopTrackingTouch(SeekBar b) { }
        });
        l.addView(t); l.addView(s);
    }
    private void closeMenu() {
        if (menu == null) return;
        menuBack = null;
        ((ViewGroup) menu.getParent()).removeView(menu);
        menu = null;
        showPad();
        screen.requestFocus();
        paused();
    }
}
