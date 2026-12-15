package com.rama.rf3s;

import android.content.Context;
import java.io.*;
import java.util.Properties;

/** Settings in a plain file, because the launcher and the game run in separate processes. */
final class Settings {
    private final File file;
    private final Properties p = new Properties();

    Settings(Context c) { file = new File(c.getFilesDir(), "settings.txt"); load(); }

    void load() {
        p.clear();
        try (InputStream i = new FileInputStream(file)) { p.load(i); } catch (IOException ignored) { }
    }
    String get(String k, String d) { return p.getProperty(k, d); }
    void set(String k, String v) {
        load();
        p.setProperty(k, v);
        File t = new File(file.getPath() + ".tmp");
        try (OutputStream o = new FileOutputStream(t)) { p.store(o, null); } catch (IOException e) { return; }
        t.renameTo(file);
    }
    /** "nintendo", "xbox" or "ps" */
    String layout() { return get("layout", "xbox"); }
    /** "auto", "on" or "off" */
    int pad() { return layout().equals("nintendo") ? 0 : layout().equals("ps") ? 2 : 1; }
    /** the button that confirms: the right one (A) with the Nintendo layout, else the bottom one */
    int yesKey() { return pad() == Glyph.NINTENDO ? android.view.KeyEvent.KEYCODE_BUTTON_B : android.view.KeyEvent.KEYCODE_BUTTON_A; }
    int noKey() { return pad() == Glyph.NINTENDO ? android.view.KeyEvent.KEYCODE_BUTTON_A : android.view.KeyEvent.KEYCODE_BUTTON_B; }
    String touch() { return get("touch", "auto"); }
    /** second screen in the style of the DS version */
    boolean second() { return get("second", "on").equals("on"); }
    /** touch button opacity in percent */
    int opacity() { try { return Math.max(10, Math.min(100, Integer.parseInt(get("opacity", "100")))); } catch (NumberFormatException e) { return 100; } }
    String game() { return get("game", ""); }

    /** On a Switch A (right) confirms and B (bottom) goes back, in the PC game it is the other way round. The game's own button settings do the swap,
        so its button pictures follow. Settings the player made in the game are left alone. */
    void bindings(Context c) {
        File f = new File(saveDir(c), "Settings.json");
        String pc = "\"KeyBindGamepad\":{\"ButtonNorth\":1,\"ButtonSouth\":3,\"ButtonEast\":2,\"ButtonWest\":4,\"LeftShoulder\":5,", sw = pc.replace("South\":3", "South\":2").replace("East\":2", "East\":3");
        boolean n = pad() == 0;
        try {
            String s = f.isFile() ? new String(java.nio.file.Files.readAllBytes(f.toPath()), "UTF-8") : FIRST, t = n ? s.replace(pc, sw) : s.replace(sw, pc);
            if (t.equals(s)) return;
            File g = new File(f.getPath() + ".new");
            java.nio.file.Files.write(g.toPath(), t.getBytes("UTF-8"));
            if (!g.renameTo(f)) g.delete();
        } catch (java.io.IOException e) { android.util.Log.w("rf3s", "button settings", e); }
    }
    /** The button (Glyph's numbers) the running game really uses for one of its own: "East" confirms and holds, "South" goes back and equips.
        Read from the game's settings, because the layout here may have been changed since the game started, or the buttons in the game's options. */
    int gameButton(Context c, String role, int otherwise) {
        try {
            String s = new String(java.nio.file.Files.readAllBytes(new File(saveDir(c), "Settings.json").toPath()), "UTF-8");
            java.util.regex.Matcher m = java.util.regex.Pattern.compile("\"KeyBindGamepad\"\\s*:\\s*\\{[^}]*\"Button" + role + "\"\\s*:\\s*(\\d+)").matcher(s);
            if (m.find()) switch (Integer.parseInt(m.group(1))) { case 1: return Glyph.Y; case 2: return Glyph.A; case 3: return Glyph.B; case 4: return Glyph.X; case 5: return Glyph.L1; case 6: return Glyph.R1; }
        } catch (java.io.IOException | NumberFormatException e) { android.util.Log.w("rf3s", "button settings", e); }
        return otherwise;
    }
    /** what the game writes at its first start */
    private static final String FIRST = "{\"Common\":{\"ScreenMode\":0,\"ResolutionW\":0,\"ResolutionH\":0,\"MSAA\":1,\"Language\":1,\"Voice\":1,\"Shadow\":1,\"PostProcess\":1,\"VSync\":1},\"KeyBindGamepad\":{\"ButtonNorth\":1,\"ButtonSouth\":3,\"ButtonEast\":2,\"ButtonWest\":4,\"LeftShoulder\":5,\"RightShoulder\":6,\"LeftTrigger\":7,\"RightTrigger\":8,\"DpadUp\":12,\"DpadDown\":13,\"DpadLeft\":14,\"DpadRight\":15,\"Start\":9,\"Select\":10,\"LeftStickUp\":17,\"LeftStickDown\":18,\"LeftStickLeft\":19,\"LeftStickRight\":20},\"KeyBindKeyboard\":{\"ButtonNorth\":19,\"ButtonSouth\":38,\"ButtonEast\":40,\"ButtonWest\":31,\"LeftShoulder\":3,\"RightShoulder\":51,\"LeftTrigger\":27,\"RightTrigger\":7,\"DpadUp\":37,\"DpadDown\":33,\"DpadLeft\":15,\"DpadRight\":18,\"Start\":1,\"Select\":55,\"LeftStickUp\":0,\"LeftStickDown\":0,\"LeftStickLeft\":0,\"LeftStickRight\":0}}";

    static File saveDir(Context c) {
        File d = new File(c.getExternalFilesDir(null), "save/appdata/Rune Factory 3 Special/76561197960265729");
        d.mkdirs();
        return d;
    }
}
