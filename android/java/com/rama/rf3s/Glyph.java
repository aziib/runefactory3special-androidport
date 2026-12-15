package com.rama.rf3s;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;

/** Draws gamepad buttons the way they look on a Nintendo, Xbox or PlayStation gamepad. */
final class Glyph {
    static final int NINTENDO = 0, XBOX = 1, PS = 2;
    /** XInput's bits. The face buttons stand for places: A bottom, B right, X left, Y top. */
    static final int UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, START = 16, SELECT = 32, L3 = 64, R3 = 128, L1 = 256, R1 = 512, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000, L2 = 1 << 20, R2 = 1 << 21, MENU = 1 << 22;
    static final String[] NAME = {"Nintendo", "Xbox", "PlayStation"};

    private static final int[] XCOLOR = {0xff6fc24a, 0xffe0473c, 0xff3f8fe0, 0xfff2b632}, PCOLOR = {0xff8fb6ff, 0xffff7a7a, 0xffff9ad6, 0xff66e0b0};
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF box = new RectF();
    private final Path path = new Path();

    Glyph() {
        line.setStyle(Paint.Style.STROKE); line.setStrokeCap(Paint.Cap.ROUND); line.setStrokeJoin(Paint.Join.ROUND);
        text.setTextAlign(Paint.Align.CENTER); text.setTypeface(Typeface.DEFAULT_BOLD);
    }
    private static int face(int id) { return id == A ? 0 : id == B ? 1 : id == X ? 2 : id == Y ? 3 : -1; }
    static String label(int style, int id) {
        int f = face(id);
        if (f >= 0) return style == NINTENDO ? "BAYX".substring(f, f + 1) : "ABXY".substring(f, f + 1);
        switch (id) {
            case L1: return style == NINTENDO ? "L" : style == XBOX ? "LB" : "L1";
            case R1: return style == NINTENDO ? "R" : style == XBOX ? "RB" : "R1";
            case L2: return style == NINTENDO ? "ZL" : style == XBOX ? "LT" : "L2";
            case R2: return style == NINTENDO ? "ZR" : style == XBOX ? "RT" : "R2";
            default: return "";
        }
    }
    private void disc(Canvas c, float x, float y, float r, int color) { fill.setColor(color); c.drawCircle(x, y, r, fill); }
    private void slab(Canvas c, float x, float y, float w, float h, float round, int color) { fill.setColor(color); box.set(x - w, y - h, x + w, y + h); c.drawRoundRect(box, round, round, fill); }

    void draw(Canvas c, int style, int id, float x, float y, float r, boolean down) {
        int edge = 0xe0141216, cap = down ? 0xf0ffffff : 0xd0343038, ink = down ? 0xff2a262e : 0xffece6e0, f = face(id);
        float e = r * 0.1f;
        if (id == L1 || id == R1 || id == L2 || id == R2) {
            slab(c, x, y, r * 1.35f, r * 0.85f, r * 0.45f, edge); slab(c, x, y, r * 1.35f - e, r * 0.85f - e, r * 0.4f, cap);
            text.setTextSize(r * 0.9f); text.setColor(ink); c.drawText(label(style, id), x, y + r * 0.32f, text); return;
        }
        disc(c, x, y, r, edge); disc(c, x, y, r - e, cap);
        line.setStrokeWidth(r * 0.15f); line.setColor(ink);
        if (f >= 0) {
            if (style == PS) {
                if (!down) line.setColor(PCOLOR[f]);
                float s = r * 0.42f;
                if (f == 0) { c.drawLine(x - s, y - s, x + s, y + s, line); c.drawLine(x - s, y + s, x + s, y - s, line); }
                else if (f == 1) c.drawCircle(x, y, s * 1.12f, line);
                else if (f == 2) c.drawRect(x - s, y - s, x + s, y + s, line);
                else { path.reset(); path.moveTo(x, y - s * 1.2f); path.lineTo(x + s * 1.2f, y + s * 0.85f); path.lineTo(x - s * 1.2f, y + s * 0.85f); path.close(); c.drawPath(path, line); }
                return;
            }
            text.setTextSize(r * 1.15f); text.setColor(style == XBOX && !down ? XCOLOR[f] : ink); c.drawText(label(style, id), x, y + r * 0.41f, text); return;
        }
        float s = r * 0.45f;
        if (id == MENU) { for (int i = -1; i <= 1; i++) c.drawLine(x - s, y + i * s * 0.8f, x + s, y + i * s * 0.8f, line); return; }
        if (style == NINTENDO) { c.drawLine(x - s, y, x + s, y, line); if (id == START) c.drawLine(x, y - s, x, y + s, line); return; }
        line.setStrokeWidth(r * 0.11f);
        if (id == START) { for (int i = -1; i <= 1; i++) c.drawLine(x - s, y + i * s * 0.65f, x + s, y + i * s * 0.65f, line); }
        else if (style == XBOX) { c.drawRect(x - s, y - s * 0.75f, x + s * 0.35f, y + s * 0.35f, line); c.drawRect(x - s * 0.35f, y - s * 0.15f, x + s, y + s * 0.95f, line); }
        else { box.set(x - s * 0.4f, y - s * 0.3f, x + s * 0.4f, y + s); c.drawRoundRect(box, s * 0.2f, s * 0.2f, line); c.drawLine(x, y - s * 0.7f, x, y - s, line); c.drawLine(x - s * 0.7f, y - s * 0.5f, x - s, y - s * 0.8f, line); c.drawLine(x + s * 0.7f, y - s * 0.5f, x + s, y - s * 0.8f, line); }
    }
    /** A cross for the directions; held is a set of the direction bits. */
    void cross(Canvas c, int style, float x, float y, float r, int held) {
        float a = r * 0.97f, b = r * 0.34f, o = r * 0.08f;
        path.reset(); Path q = new Path();
        path.addRoundRect(x - a, y - b, x + a, y + b, o, o, Path.Direction.CW); q.addRoundRect(x - b, y - a, x + b, y + a, o, o, Path.Direction.CW); path.op(q, Path.Op.UNION);
        if (style == XBOX) disc(c, x, y, r * 1.05f, 0x90141216);
        fill.setColor(0xd0343038); c.drawPath(path, fill); line.setColor(0xe0141216); line.setStrokeWidth(r * 0.06f); c.drawPath(path, line);
        int[][] d = {{UP, 0, -1}, {DOWN, 0, 1}, {LEFT, -1, 0}, {RIGHT, 1, 0}};
        for (int[] k : d) {
            float m = r * 0.68f, s = r * 0.16f, cx = x + k[1] * m, cy = y + k[2] * m;
            path.reset(); path.moveTo(cx + k[1] * s, cy + k[2] * s); path.lineTo(cx - k[1] * s + k[2] * s * 1.2f, cy - k[2] * s + k[1] * s * 1.2f); path.lineTo(cx - k[1] * s - k[2] * s * 1.2f, cy - k[2] * s - k[1] * s * 1.2f); path.close();
            fill.setColor((held & k[0]) != 0 ? 0xffffffff : 0xffb9b0aa); c.drawPath(path, fill);
        }
    }
}
