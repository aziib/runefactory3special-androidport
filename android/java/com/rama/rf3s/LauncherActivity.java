package com.rama.rf3s;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.view.Gravity;
import android.view.KeyEvent;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.io.*;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

public final class LauncherActivity extends Activity {
    private static final int PICK_GAME = 1, IMPORT_SAVE = 2, EXPORT_SAVE = 3;
    private static final String SAVE_NAME = "(?i)(SaveData\\d+|SaveSystem)\\.sav";
    private static final String EXE = "Rune Factory 3 Special.exe", DATA = "Rune Factory 3 Special_Data/", PLUG = DATA + "Plugins/x86_64/";
    private static final String[] FILES = {EXE, "UnityPlayer.dll", "GameAssembly.dll", "baselib.dll", PLUG + "SanDLL.dll", PLUG + "steam_api64.dll", PLUG + "cri_ware_unity.dll", PLUG + "Live2DCubismCore.dll", PLUG + "lib_burst_generated.dll", DATA + "globalgamemanagers", DATA + "il2cpp_data/Metadata/global-metadata.dat"};
    private static final String[][] SUMS = {
        {"UnityPlayer.dll", "c71c693c5415ef9f93aa25aa91ad62cb40c4057a92354b1f4fd1c690667b30ca"},
        {"GameAssembly.dll", "f382a8d18cfdb139858a0bf082f565d4d7b4d0e5aa9c1b851f3da1f64c995905"},
        {PLUG + "SanDLL.dll", "c0ba263dba9ca34710f54070961bf5eb43adfed194001aad47e112ae1f45caf1"},
    };
    /** Valve's own file. A copy with another one is not the game as Steam installs it */
    private static final String STEAM = "4df999c0c8cb12589f0864d52be5d4c775577aeb27fee28b49b188f9ba083eea";
    private Settings set;
    private TextView status, gameCheck, saveCheck;
    private Button start, touch, second, cheats;
    private boolean onCheats;
    private LayoutRow layouts;
    private LayoutRow.Sample preview;
    private ScrollView main;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (!isTaskRoot()) { finish(); return; }  // the icon was tapped while a game is running: go back to it
        set = new Settings(this);
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        int p = Ui.dp(this, 28);
        l.setPadding(p, p, p, p);
        l.addView(Ui.text(this, "Rune Factory 3 Special", 28, Ui.TEXT));
        l.addView(gameCheck = check());
        l.addView(status = Ui.text(this, "", 14, Ui.DIM));
        status.setPadding(Ui.dp(this, 30), 0, 0, 0);
        l.addView(saveCheck = check());
        l.addView(start = Ui.button(this, "Start game", true, v -> startGame()));
        l.addView(Ui.button(this, "Choose the PC game folder", false, v -> pickGame()));
        l.addView(layouts = new LayoutRow(this, set));
        l.addView(touch = Ui.button(this, "", false, v -> {
            set.set("touch", set.touch().equals("auto") ? "on" : set.touch().equals("on") ? "off" : "auto");
            refresh();
        }));
        l.addView(second = Ui.button(this, "", false, v -> {
            set.set("second", set.second() ? "off" : "on");
            refresh();
        }));
        l.addView(cheats = Ui.button(this, "", false, v -> openCheats()));
        TextView ot = Ui.text(this, "", 16, Ui.TEXT);
        ot.setPadding(Ui.dp(this, 18), Ui.dp(this, 16), 0, 0);
        SeekBar bar = new SeekBar(this);
        preview = new LayoutRow.Sample(this);
        bar.setMax(18); bar.setKeyProgressIncrement(1);  // 10% to 100% in steps of 5
        bar.setPadding(Ui.dp(this, 24), Ui.dp(this, 12), Ui.dp(this, 24), Ui.dp(this, 12));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar s, int v, boolean user) {
                int o = 10 + v * 5;
                ot.setText("Touch button opacity: " + o + "%"); preview.setAlpha(o / 100f);
                if (user) set.set("opacity", "" + o);
            }
            @Override public void onStartTrackingTouch(SeekBar s) { }
            @Override public void onStopTrackingTouch(SeekBar s) { }
        });
        ot.setText("Touch button opacity: " + set.opacity() + "%"); preview.setAlpha(set.opacity() / 100f); bar.setProgress(set.opacity() / 5 - 2);
        l.addView(ot); l.addView(bar); l.addView(preview, new LinearLayout.LayoutParams(-1, Ui.dp(this, 84)));
        l.addView(Ui.button(this, "Import saves from a zip", false, v ->
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), IMPORT_SAVE)));
        l.addView(Ui.button(this, "Export saves to a zip", false, v ->
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip").putExtra(Intent.EXTRA_TITLE, "rf3s-saves.zip"), EXPORT_SAVE)));
        setContentView(main = page(l));
        start.requestFocus();
    }
    private ScrollView page(LinearLayout l) {
        ScrollView s = new ScrollView(this);
        FrameLayout f = new FrameLayout(this);
        f.addView(l, new FrameLayout.LayoutParams(Math.min(Ui.dp(this, 620), getResources().getDisplayMetrics().widthPixels), -2, Gravity.CENTER_HORIZONTAL));
        s.addView(f);
        return s;
    }
    private void openCheats() {
        onCheats = true;
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        int p = Ui.dp(this, 28);
        l.setPadding(p, p, p, p);
        l.addView(Ui.text(this, "Cheats", 28, Ui.TEXT));
        Button done = Ui.button(this, "Done", true, v -> closeCheats());
        l.addView(done);
        l.addView(Ui.button(this, "Turn all cheats off", false, v -> { Cheats.clear(set); openCheats(); }));
        Cheats.fill(this, l, set);
        setContentView(page(l));
        done.requestFocus();
    }
    private void closeCheats() {
        onCheats = false;
        setContentView(main);
        refresh();
        cheats.requestFocus();
    }
    @Override public void onBackPressed() { if (onCheats) closeCheats(); else super.onBackPressed(); }
    @Override protected void onResume() { super.onResume(); set.load(); refresh(); }

    private TextView check() {
        TextView t = Ui.text(this, "", 17, Ui.TEXT);
        t.setPadding(0, Ui.dp(this, 10), 0, Ui.dp(this, 2));
        return t;
    }
    private static void mark(TextView t, boolean ok, String s) {
        android.text.SpannableString x = new android.text.SpannableString((ok ? "\u2714" : "\u25CB") + "  " + s);
        x.setSpan(new android.text.style.ForegroundColorSpan(ok ? 0xff6fe0a8 : Ui.DIM), 0, 1, 0);
        t.setText(x);
    }

    private static boolean hasFiles() { return Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager(); }

    /** null when the folder is usable, otherwise what is wrong with it */
    private String problem(String dir) {
        if (dir.isEmpty()) return "Choose the folder with \"Rune Factory 3 Special.exe\" from your Steam copy of the game.";
        if (!hasFiles()) return "Allow access to files so the game can read its folder.";
        for (String n : FILES)
            if (!new File(dir, n).isFile()) return n + " is missing in " + dir + ".";
        File[] parts = new File(dir, DATA + "StreamingAssets/aa/StandaloneWindows64").listFiles();
        if (parts == null || parts.length < 4000) return "The game's data is not complete: " + (parts == null ? 0 : parts.length) + " of about 4,400 files are there. Copy the whole folder again.";
        return null;
    }
    void refresh() {
        String e = problem(set.game());
        mark(gameCheck, e == null, e == null ? "Game folder loaded" : "Game folder not loaded");
        status.setText(e != null ? e : set.game());
        int n = 0;
        boolean sys = false;
        File[] fs = Settings.saveDir(this).listFiles();
        if (fs != null) for (File f : fs) if (f.length() > 0 && f.getName().matches(SAVE_NAME)) { if (f.getName().equalsIgnoreCase("SaveSystem.sav")) sys = true; else n++; }
        mark(saveCheck, n > 0, n > 0 ? "Saves loaded: " + n + (n == 1 ? " slot" : " slots") : sys ? "No saved games yet (only game settings)" : "No saves yet");
        start.setAlpha(e == null ? 1 : 0.5f);
        layouts.refresh(); preview.setStyle(set.pad());
        touch.setText("Touch buttons: " + (set.touch().equals("auto") ? "Only without a gamepad" : set.touch().equals("on") ? "Always" : "Never"));
        int on = Cheats.count(set);
        cheats.setText("Cheats: " + (on == 0 ? "Off" : on + " on"));
        second.setText("Second screen: " + (set.second() ? "On" : "Off") + (SecondScreen.find(this, getWindowManager().getDefaultDisplay()) == null ? " (no second display found)" : ""));
    }
    private boolean askFiles() {
        if (hasFiles()) return false;
        new AlertDialog.Builder(this).setTitle("Access to files")
            .setMessage("The game reads its files straight from the folder you choose, so Android has to allow file access for this app.")
            .setPositiveButton("Open settings", (d, w) ->
                startActivity(new Intent(android.provider.Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName()))))
            .setNegativeButton("Cancel", null).show();
        return true;
    }
    private void pickGame() { if (!askFiles()) startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_GAME); }
    private void startGame() {
        if (problem(set.game()) == null) startActivity(new Intent(this, GameActivity.class));
        else pickGame();
    }

    @Override protected void onActivityResult(int req, int res, Intent d) {
        super.onActivityResult(req, res, d);
        if (res != RESULT_OK || d == null || d.getData() == null) return;
        Uri u = d.getData();
        if (req == IMPORT_SAVE) { importSaves(u); return; }
        if (req == EXPORT_SAVE) { exportSaves(u); return; }
        String path = realPath(u);
        if (path == null) { say("This folder is not on the device or its memory card."); return; }
        if (!new File(path, EXE).isFile()) {  // choosing the folder above the game is an easy mistake
            File[] sub = new File(path).listFiles();
            if (sub != null) for (File f : sub) if (new File(f, EXE).isFile()) { path = f.getPath(); break; }
        }
        String e = problem(path);
        if (e != null) { say(e); return; }
        confirm(path);
    }
    /** Shows what was found before anything is saved. The program files are compared with the Steam version this port was made with. */
    private void confirm(String path) {
        AlertDialog busy = new AlertDialog.Builder(this).setMessage("Checking the game files\u2026").setCancelable(false).show();
        new Thread(() -> {
            String known = "";
            for (int i = 0; i < SUMS.length; i++) if (!SUMS[i][1].equals(sum(new File(path, SUMS[i][0])))) known += (known.isEmpty() ? "" : ", ") + new File(SUMS[i][0]).getName();
            long[] n = new long[2];
            measure(new File(path), n);
            String bad = known;
            boolean steam = STEAM.equals(sum(new File(path, PLUG + "steam_api64.dll")));
            runOnUiThread(() -> {
                busy.dismiss();
                if (isFinishing()) return;
                if (!steam) { say("This is not the game as Steam installs it: steam_api64.dll was changed. Copy the folder again from your own Steam installation."); return; }
                String m = "Folder: " + path + "\n\nSize: " + String.format(Locale.US, "%.1f GB in %,d files", n[1] / 1073741824.0, n[0]) + "\nProgram files: "
                    + (bad.isEmpty() ? "the tested Steam version \u2714" : "not the tested version (" + bad + "). An update or a changed copy may not work.") + "\n\nUse this folder? The game is only read from it, nothing in it is changed.";
                new AlertDialog.Builder(this).setTitle(bad.isEmpty() ? "Rune Factory 3 Special found" : "Different version found").setMessage(m)
                    .setPositiveButton(bad.isEmpty() ? "Use this folder" : "Use it anyway", (d, w) -> { set.set("game", path); refresh(); start.requestFocus(); })
                    .setNeutralButton("Choose another", (d, w) -> pickGame()).setNegativeButton("Cancel", null).show();
            });
        }).start();
    }
    private static void measure(File f, long[] n) {
        File[] fs = f.listFiles();
        if (fs == null) { n[0]++; n[1] += f.length(); } else for (File x : fs) measure(x, n);
    }
    private static String sum(File f) {
        try (InputStream i = new FileInputStream(f)) {
            java.security.MessageDigest d = java.security.MessageDigest.getInstance("SHA-256");
            byte[] b = new byte[1 << 18];
            for (int k; (k = i.read(b)) > 0; ) d.update(b, 0, k);
            StringBuilder s = new StringBuilder();
            for (byte x : d.digest()) s.append(String.format("%02x", x));
            return s.toString();
        } catch (Exception e) { return ""; }
    }
    private static String realPath(Uri tree) {
        if (!"com.android.externalstorage.documents".equals(tree.getAuthority())) return null;
        String[] id = DocumentsContract.getTreeDocumentId(tree).split(":", 2);
        String home = Environment.getExternalStorageDirectory().getPath();
        String base = id[0].equals("primary") ? home : id[0].equals("home") ? home + "/Documents" : "/storage/" + id[0];
        return id.length > 1 && !id[1].isEmpty() ? base + "/" + id[1] : base;
    }
    private void say(String s) { new AlertDialog.Builder(this).setMessage(s).setPositiveButton("OK", null).show(); }

    private void importSaves(Uri u) {
        List<String> names = new ArrayList<>();
        File tmp = new File(getCacheDir(), "import");
        tmp.mkdirs();
        try (ZipInputStream z = new ZipInputStream(new BufferedInputStream(getContentResolver().openInputStream(u)))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                String n = e.getName().replace('\\', '/');
                n = n.substring(n.lastIndexOf('/') + 1);
                if (e.isDirectory() || !n.matches(SAVE_NAME)) continue;
                n = proper(n);
                long total = 0;
                try (OutputStream o = new FileOutputStream(new File(tmp, n))) {
                    byte[] b = new byte[65536];
                    for (int k; (k = z.read(b)) > 0; ) {
                        total += k;
                        if (total > 64 << 20) throw new IOException(n + " is too large to be a save");
                        o.write(b, 0, k);
                    }
                }
                if (!names.contains(n)) names.add(n);
            }
        } catch (Exception e) { say("The zip could not be read: " + e.getMessage()); return; }
        if (names.isEmpty()) { say("No Rune Factory 3 Special saves were found in this zip. They are named like SaveData0.sav and SaveSystem.sav."); return; }
        new AlertDialog.Builder(this).setTitle("Import saves")
            .setMessage("Import " + String.join(", ", names) + "? Saves with the same name are replaced, and the old ones are kept as .bak files.")
            .setPositiveButton("Import", (d, w) -> {
                File dir = Settings.saveDir(this);
                try {
                    for (String n : names) {
                        File to = new File(dir, n);
                        if (to.exists()) {
                            File bak = new File(dir, n + ".bak");
                            bak.delete();
                            if (!to.renameTo(bak)) throw new IOException("could not back up " + n);
                        }
                        try (InputStream i = new FileInputStream(new File(tmp, n)); OutputStream o = new FileOutputStream(to)) { copy(i, o); }
                    }
                    refresh();
                    say("Imported " + names.size() + (names.size() == 1 ? " file." : " files."));
                } catch (IOException e) { say("Import failed: " + e.getMessage()); }
            }).setNegativeButton("Cancel", null).show();
    }
    private static String proper(String n) { return n.toLowerCase(Locale.ROOT).replace("savedata", "SaveData").replace("savesystem", "SaveSystem"); }
    private void exportSaves(Uri u) {
        int n = 0;
        File[] fs = Settings.saveDir(this).listFiles();
        try (ZipOutputStream z = new ZipOutputStream(new BufferedOutputStream(getContentResolver().openOutputStream(u)))) {
            if (fs != null) for (File f : fs) if (f.getName().matches(SAVE_NAME)) {
                z.putNextEntry(new ZipEntry(f.getName()));
                try (InputStream i = new FileInputStream(f)) { copy(i, z); }
                z.closeEntry();
                n++;
            }
        } catch (Exception e) { say("Export failed: " + e.getMessage()); return; }
        say(n == 0 ? "There are no saves yet, so the zip is empty." : "Exported " + n + (n == 1 ? " file." : " files."));
    }
    private static void copy(InputStream i, OutputStream o) throws IOException {
        byte[] b = new byte[65536];
        for (int k; (k = i.read(b)) > 0; ) o.write(b, 0, k);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {  // gamepad A presses the focused button
        if (e.getKeyCode() == set.yesKey()) e = new KeyEvent(e.getAction(), KeyEvent.KEYCODE_DPAD_CENTER);
        return super.dispatchKeyEvent(e);
    }
}
