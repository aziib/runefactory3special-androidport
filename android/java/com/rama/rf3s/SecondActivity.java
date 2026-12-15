package com.rama.rf3s;

import android.app.Activity;
import android.os.Bundle;

/** The second screen for devices that do not allow a Presentation on their second display. */
public final class SecondActivity extends Activity {
    private static SecondActivity open;
    private SecondScreen.Panel panel;

    static boolean open() { return open != null; }
    static void close() { if (open != null) { open.finish(); open = null; } }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (GameActivity.current == null) { finish(); return; }
        open = this;
        panel = new SecondScreen.Panel(this);
        SecondScreen.setup(getWindow(), panel);
        setContentView(panel);
    }
    @Override protected void onStart() { super.onStart(); if (panel != null) panel.start(); }
    @Override protected void onStop() { if (panel != null) panel.stop(); super.onStop(); }
    @Override protected void onDestroy() { if (open == this) open = null; super.onDestroy(); }
}
