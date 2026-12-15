package com.rama.rf3s;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

/** On-screen buttons. The whole state is worked out again from all fingers on every touch event. */
final class TouchPad extends View {
    interface Listener {
        void padState(int buttons, int lx, int ly, int lt, int rt);
        void padMenu();
    }
    private static final class Key { int id; float x, y, r; boolean down; }
    private static final int[] IDS = {Glyph.A, Glyph.B, Glyph.X, Glyph.Y, Glyph.L1, Glyph.L2, Glyph.R1, Glyph.R2, Glyph.SELECT, Glyph.START, Glyph.MENU};
    private final Key[] keys = new Key[IDS.length];
    private final Glyph glyph = new Glyph();
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Listener out;
    private int style, stickFinger = -1, dpad;
    private float u, stickX, stickY, stickR, knobX, knobY, padX, padY, padR;

    TouchPad(Context c, Listener l) { super(c); out = l; for (int i = 0; i < keys.length; i++) { keys[i] = new Key(); keys[i].id = IDS[i]; } }
    void setStyle(int s) { style = s; invalidate(); }

    private void at(int i, float x, float y, float r) { keys[i].x = x; keys[i].y = y; keys[i].r = r; }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        u = Math.min(h / 100f, w / 170f);  // 1 unit = 1% of the height on a 16:9 screen
        float fx = w - 21 * u, fy = h - 24 * u, d = 11.5f * u, r = 7 * u;
        at(0, fx, fy + d, r); at(1, fx + d, fy, r); at(2, fx - d, fy, r); at(3, fx, fy - d, r);
        at(4, 13 * u, 25 * u, 6 * u); at(5, 13 * u, 10 * u, 6 * u); at(6, w - 13 * u, 25 * u, 6 * u); at(7, w - 13 * u, 10 * u, 6 * u);
        at(8, w / 2f - 12 * u, h - 7 * u, 4.5f * u); at(9, w / 2f + 12 * u, h - 7 * u, 4.5f * u); at(10, w / 2f, 6 * u, 4.5f * u);
        stickX = knobX = 22 * u; stickY = knobY = h - 24 * u; stickR = 14 * u;
        padX = 50 * u; padY = h - 15 * u; padR = 11 * u;
    }
    @Override protected void onDraw(Canvas c) {
        p.setStyle(Paint.Style.FILL); p.setColor(0x50141216); c.drawCircle(stickX, stickY, stickR, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(0.5f * u); p.setColor(0x80ffffff); c.drawCircle(stickX, stickY, stickR, p);
        p.setStyle(Paint.Style.FILL); p.setColor(0xb0343038); c.drawCircle(knobX, knobY, 6f * u, p); p.setColor(0x60ffffff); c.drawCircle(knobX, knobY, 4.6f * u, p);
        glyph.cross(c, style, padX, padY, padR, dpad);
        for (Key k : keys) glyph.draw(c, style, k.id, k.x, k.y, k.r, k.down);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int act = e.getActionMasked(), ix = e.getActionIndex();
        int gone = act == MotionEvent.ACTION_POINTER_UP || act == MotionEvent.ACTION_UP ? ix : -1;
        boolean cancel = act == MotionEvent.ACTION_CANCEL;
        if ((act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) && stickFinger < 0
            && Math.hypot(e.getX(ix) - stickX, e.getY(ix) - stickY) < stickR * 1.4f) stickFinger = e.getPointerId(ix);
        boolean menuWas = keys[10].down;
        for (Key k : keys) k.down = false;
        float lx = 0, ly = 0;
        boolean stick = false;
        dpad = 0;
        for (int i = 0; i < e.getPointerCount() && !cancel; i++) {
            if (i == gone) continue;
            float x = e.getX(i), y = e.getY(i);
            if (e.getPointerId(i) == stickFinger) {
                float dx = (x - stickX) / stickR, dy = (y - stickY) / stickR, m = (float) Math.hypot(dx, dy);
                if (m > 1) { dx /= m; dy /= m; }
                lx = dx; ly = dy; stick = true;
                continue;
            }
            float px = x - padX, py = y - padY, pm = (float) Math.hypot(px, py);
            if (pm < padR * 1.25f && pm > padR * 0.2f) {
                if (px > pm * 0.4f) dpad |= Glyph.RIGHT;
                if (px < -pm * 0.4f) dpad |= Glyph.LEFT;
                if (py > pm * 0.4f) dpad |= Glyph.DOWN;
                if (py < -pm * 0.4f) dpad |= Glyph.UP;
                continue;
            }
            Key best = null;
            float bd = 1.35f;
            for (Key k : keys) { float q = (float) Math.hypot(x - k.x, y - k.y) / k.r; if (q < bd) { bd = q; best = k; } }
            if (best != null) best.down = true;
        }
        if (!stick) stickFinger = -1;
        knobX = stickX + lx * stickR; knobY = stickY + ly * stickR;
        int b = dpad;
        for (Key k : keys) if (k.down && k.id < 0x10000) b |= k.id;
        out.padState(b, (int) (lx * 32767), (int) (-ly * 32767), keys[5].down ? 255 : 0, keys[7].down ? 255 : 0);
        invalidate();
        if (menuWas && !keys[10].down && gone >= 0) { performClick(); out.padMenu(); }
        return true;
    }
    @Override public boolean performClick() { return super.performClick(); }

    void release() {
        for (Key k : keys) k.down = false;
        dpad = 0; stickFinger = -1; knobX = stickX; knobY = stickY;
        out.padState(0, 0, 0, 0, 0);
        invalidate();
    }
}
