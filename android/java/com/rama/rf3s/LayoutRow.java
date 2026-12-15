package com.rama.rf3s;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Choice of the button layout: three cards that show the buttons as the game and the touch screen will show them. */
final class LayoutRow extends LinearLayout {
    static final String[] KEY = {"nintendo", "xbox", "ps"};
    private final Settings set;
    private final View[] cards = new View[3];

    LayoutRow(Context c, Settings s) {
        super(c);
        set = s;
        setOrientation(VERTICAL);
        TextView t = Ui.text(c, "Button layout", 16, Ui.TEXT);
        t.setPadding(Ui.dp(c, 18), Ui.dp(c, 16), 0, 0);
        addView(t);
        LinearLayout row = new LinearLayout(c);
        for (int i = 0; i < 3; i++) {
            int n = i;
            LinearLayout card = new LinearLayout(c);
            card.setOrientation(VERTICAL); card.setGravity(Gravity.CENTER);
            card.setPadding(Ui.dp(c, 8), Ui.dp(c, 10), Ui.dp(c, 8), Ui.dp(c, 10));
            Face f = new Face(c, i);
            card.addView(f, new LinearLayout.LayoutParams(-1, Ui.dp(c, 92)));
            TextView name = Ui.text(c, Glyph.NAME[i], 15, Ui.TEXT);
            name.setGravity(Gravity.CENTER);
            card.addView(name, new LinearLayout.LayoutParams(-1, -2));
            card.setFocusable(true); card.setClickable(true);
            card.setContentDescription(Glyph.NAME[i] + " button layout");
            card.setOnClickListener(v -> { set.set("layout", KEY[n]); ((LauncherActivity) c).refresh(); });
            card.setOnFocusChangeListener((v, on) -> refresh());
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, -2, 1);
            p.setMargins(i == 0 ? 0 : Ui.dp(c, 8), Ui.dp(c, 8), 0, 0);
            row.addView(card, p);
            cards[i] = card;
        }
        addView(row);
    }
    void refresh() {
        for (int i = 0; i < 3; i++) {
            boolean on = set.pad() == i;
            GradientDrawable g = new GradientDrawable();
            g.setCornerRadius(Ui.dp(getContext(), 10));
            g.setColor(on ? 0xff4a3426 : Ui.PANEL);
            if (cards[i].isFocused()) g.setStroke(Ui.dp(getContext(), 3), 0xffe9d9a6); else if (on) g.setStroke(Ui.dp(getContext(), 2), Ui.GREEN);
            cards[i].setBackground(g); cards[i].setSelected(on);
        }
    }

    /** The four face buttons in their places. */
    private static final class Face extends View {
        private final Glyph g = new Glyph();
        private final int style;
        Face(Context c, int s) { super(c); style = s; }
        @Override protected void onDraw(Canvas c) {
            float x = getWidth() / 2f, y = getHeight() / 2f, d = getHeight() * 0.31f, r = getHeight() * 0.185f;
            g.draw(c, style, Glyph.A, x, y + d, r, false); g.draw(c, style, Glyph.B, x + d, y, r, false); g.draw(c, style, Glyph.X, x - d, y, r, false); g.draw(c, style, Glyph.Y, x, y - d, r, false);
        }
    }
    /** A row of buttons to judge the opacity by. */
    static final class Sample extends View {
        private final Glyph g = new Glyph();
        private int style;
        Sample(Context c) { super(c); }
        void setStyle(int s) { style = s; invalidate(); }
        @Override protected void onDraw(Canvas c) {
            float y = getHeight() / 2f, r = getHeight() * 0.27f, s = r * 3, x = getWidth() / 2f - 3.1f * s;
            g.cross(c, style, x, y, r * 1.4f, 0);
            int[] id = {Glyph.L1, Glyph.A, Glyph.B, Glyph.X, Glyph.Y, Glyph.R1};
            for (int i = 0; i < 6; i++) g.draw(c, style, id[i], x + (i + 1.1f) * s, y, r, false);
        }
    }
}
