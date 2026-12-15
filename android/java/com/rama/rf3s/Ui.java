package com.rama.rf3s;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

final class Ui {
    static final int TEXT = 0xfff6efe8, DIM = 0xffbdb0a9, GREEN = 0xffb0562f, PANEL = 0xff2c2530;

    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }

    static TextView text(Context c, String s, float size, int color) {
        TextView t = new TextView(c);
        t.setText(s); t.setTextSize(size); t.setTextColor(color);
        return t;
    }
    private static GradientDrawable shape(Context c, int fill, int stroke) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill); g.setCornerRadius(dp(c, 8));
        if (stroke != 0) g.setStroke(dp(c, 3), stroke);
        return g;
    }
    static Button button(Context c, String s, boolean strong, View.OnClickListener l) {
        Button b = new Button(c);
        b.setText(s); b.setAllCaps(false); b.setTextSize(16); b.setTextColor(TEXT);
        b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        b.setPadding(dp(c, 18), dp(c, 12), dp(c, 18), dp(c, 12));
        b.setMinHeight(dp(c, 52)); b.setStateListAnimator(null);
        int fill = strong ? GREEN : PANEL;
        StateListDrawable d = new StateListDrawable();  // a clear outline when chosen with a gamepad
        d.addState(new int[]{android.R.attr.state_focused}, shape(c, fill, 0xffe9d9a6));
        d.addState(new int[]{}, shape(c, fill, 0));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40ffffff), d, null));
        b.setOnClickListener(l);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(c, 8);
        b.setLayoutParams(p);
        return b;
    }
}
