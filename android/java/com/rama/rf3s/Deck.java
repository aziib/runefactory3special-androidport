package com.rama.rf3s;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Everything the second screen shows and how it is laid out. It draws through {@link Gfx} and knows nothing about Android,
 * so the same code also draws the previews on the PC (tools/Preview.java).
 */
final class Deck {
    /** A picture: its size, and the part of it that is not empty */
    static class Pic { float w, h, l, t, r, b; }
    static volatile Deck current;  // the one on the screen, for the game's side
    Deck() { current = this; }

    interface Gfx {
        void box(float x, float y, float w, float h, float round, int top, int bottom);
        void frame(float x, float y, float w, float h, float round, float thick, int color);
        void dot(float x, float y, float r, int color);
        /** A petal, leaf or drop: an ellipse turned by some degrees */
        void leaf(float x, float y, float w, float h, float turn, int color);
        /** bold or not; align: 0 left, 1 centre, 2 right; y is the base line */
        void text(String s, float x, float y, float size, boolean bold, int align, int color);
        float width(String s, float size, boolean bold);
        /** The part (l, t, r, b) of a picture */
        void image(Pic p, float l, float t, float r, float b, float x, float y, float w, float h, float alpha);
        /** A soft light, brightest in the middle */
        void glow(float x, float y, float rx, float ry, int color);
        void clip(float x, float y, float w, float h);
        void unclip();
        /** Everything up to pop() is moved, then turned (degrees) and scaled around (px, py), and as visible as alpha says */
        void push(float dx, float dy, float turn, float scale, float px, float py, float alpha);
        void pop();
        /** null while it is still loading or when the game has no such picture */
        Pic pic(String name);
    }

    static final class Dot { int face; float x, y; }
    static final class State {
        String scene = "off";  // off (title), movie, event (cutscene), talk, field, menu
        int season = -1, year, day, hour, minute, week = -1, weather = -1, money = -1, hp, rp, level;
        String map = "", place = "";
        boolean quick; int quickCat = -1, quickId; String quickName = "";  // the game's quick bar (L1)
        int page;  // the open page of the menu (the DS code's scene number); what its cursor is on:
        String name = "", item = "", row = "", info = "", facts = "", power = "", then = "";
        final List<Dot> people = new ArrayList<>();
        final List<int[]> tiles = new ArrayList<>();  // the random dungeon: piece, column, row

        static State read(String text) {
            State s = new State();
            for (String l : text.split("\n")) {
                int sp = l.indexOf(' ');
                String k = sp < 0 ? l : l.substring(0, sp), v = sp < 0 ? "" : l.substring(sp + 1);
                String[] a = v.split(" ");
                try {
                    switch (k) {
                        case "scene": s.scene = v; break;
                        case "time": s.year = n(a, 0); s.season = n(a, 1); s.day = n(a, 2); s.hour = n(a, 3); s.minute = n(a, 4); break;
                        case "weather": s.weather = n(a, 0); s.week = n(a, 1); break;
                        case "money": s.money = n(a, 0); break;
                        case "stat": s.hp = n(a, 0); s.rp = n(a, 1); s.level = n(a, 2); break;
                        case "pic": s.map = v; break;
                        case "place": s.place = v.replace('\u0001', ' ').trim(); break;
                        case "quick": s.quick = a.length > 0 && a[0].equals("open"); s.quickCat = n(a, 1); s.quickId = n(a, 2); s.quickName = v.split(" ", 4).length > 3 ? v.split(" ", 4)[3].trim() : ""; break;
                        case "page": s.page = n(a, 0); break;
                        case "name": s.name = line(v); break;
                        case "item": s.item = v.trim(); break;
                        case "row": s.row = line(v); break;
                        case "info": s.info = line(v); break;
                        case "facts": s.facts = v.replace('\u0001', '\n'); break;
                        case "power": s.power = v; break;
                        case "then": s.then = v; break;
                        case "npc": { Dot d = new Dot(); d.face = n(a, 0); d.x = n(a, 1); d.y = n(a, 2); s.people.add(d); break; }
                        case "tile": s.tiles.add(new int[]{n(a, 0), n(a, 1), n(a, 2)}); break;
                        default:
                    }
                } catch (RuntimeException ignored) { }
            }
            return s;
        }
        private static String line(String v) { return v.replace('\u0001', '\n').trim(); }
        private static int n(String[] a, int i) { return Integer.parseInt(a[i]); }
        boolean known() { return season >= 0 && day > 0; }
    }

    // colours taken from the game's own frames and menus
    static final int CREAM = 0xfffdf6e0, DIM = 0xffb9d3d6, WINE1 = 0xffa8283a, WINE2 = 0xff6e0f1e, SILVER = 0xffd9d4d0, INK1 = 0xff274a63, INK2 = 0xff0f2c42, WELL = 0x90081a28;
    // the game's names of its people and skills in all its languages, to find their pictures
    private static final String[] PEOPLE = {"Shara|希雅|시아|シア", "Collette|小可拉|쇼콜라|ショコラ", "Marian|瑪麗歐|玛丽安|마리온|マリオン", "Karina|卡琳|카린|カリン", "Pia|佩露夏|Pía|페르샤|ペルシャ", "Sofia|索菲婭|索菲娅|Sofía|소피아|ソフィア", "Sakuya|咲耶|사쿠야|さくや", "Carmen|伊奧|伊奥|이온|イオン", "Raven|多娜|투나|トゥーナ", "Wells|維爾茲|威尔兹|웰스|ウェルズ", "Monica|莫妮卡|Mónica|모니카|モニカ", "Gaius|加基|가지|ガジ", "Blaise|格魯汀|格尔汀|글루텐|グルテン", "Bernd|拉斯庫|拉斯克|Rusk|러스크|ラスク", "Marjorie|瑪祖莉|玛洁莉|마죠리|マージョリー", "Hazel|海澤爾|海泽尔|헤이즐|ヘーゼル", "Sherman|頓查寇斯|唐查科斯|돈챠코스|ドンチャコス", "Evelyn|艾莉莎|엘리자|エリザ", "Shino|東雲|东云|시노노메|しののめ", "Carlos|卡爾洛斯|卡尔洛斯|카를로스|カルロス", "Kuruna|克璐璐法|크루루파|クルルファ", "Ondorus|翁多爾法|恩德珐|온도루파|オンドルファ", "Zaid|傑杰|泽杰|제제|ゼゼ", "Daria|達麗婭|达丽娅|달리아|ダリア"},
        SKILLS = {"雙手劍技能|双手剑技能|Long Sword|Espada larga|Langschwert|양손검 스킬|Épée longue|両手剣スキル", "槍技能|枪技能|Spear|Lanza|Speer|창 스킬|Lance|槍スキル", "斧、錘技能|斧、锤技能|Axe/Hammer|Hacha/Martillo|Axt/Hammer|도끼, 해머 스킬|Hache/Marteau|斧、ハンマースキル", "雙劍技能|双剑技能|Dual Blades|Espadas gemelas|Doppelklingen|쌍검 스킬|Lames doubles|双剣スキル", "拳技能|拳套技能|Fist|Puño|Faust|권(너클) 스킬|Poing|拳スキル", "火技能|Fire|Fuego|Feuer|파이어 스킬|Feu|ファイアースキル", "水技能|Water|Agua|Wasser|워터 스킬|Eau|ウォータースキル", "土技能|Earth|Tierra|Erde|어스 스킬|Terre|アーススキル", "風技能|风技能|Wind|Viento|윈드 스킬|Vent|ウィンドスキル", "光技能|Light|Luz|Licht|라이트 스킬|Lumière|ライトスキル", "暗技能|Dark|Oscuridad|Dunkel|다크 스킬|Obscurité|ダークスキル", "愛技能|爱技能|Love|Amor|Liebe|러브 스킬|Amour|ラブスキル", "農耕技能|农耕技能|Farming|Agricultura|Feldarbeit|농경 스킬|Agriculture|農耕スキル", "伐木技能|采伐技能|Logging|Tala|Holzfällen|벌목 스킬|Abattage|伐採スキル", "採掘技能|采掘技能|Mining|Minería|Abbau|채굴 스킬|Extraction|採掘スキル", "釣魚技能|钓鱼技能|Fishing|Pesca|Angeln|낚시 스킬|Pêche|釣りスキル", "料理技能|Cooking|Cocina|Kochen|요리 스킬|Cuisine|料理スキル", "鍛造技能|锻造技能|Forging|Forja|Schmieden|제련 스킬|Forge|鍛冶スキル", "調合技能|调合技能|Chemistry|Química|Chemie|조합 스킬|Chimie|調合スキル", "加工技能|Crafting|Fabricación|Fertigung|세공 스킬|Artisanat|細工スキル", "探索技能|Searching|Exploración|Suchen|탐색 스킬|Recherche|探索スキル", "步行技能|Walking|Caminar|Gehen|보행 스킬|Marche|歩行スキル", "睡眠成長技能|睡眠成长技能|Sleeping|Dormir|Schlafen|수면 성장 스킬|Sommeil|睡眠成長スキル", "進餐成長技能|进餐成长技能|Eating|Comer|Essen|식사 성장 스킬|Alimentation|食事成長スキル"},
        SKILL_PIC = {"I_WeaponB00", "I_WeaponC00", "I_WeaponD00", "I_WeaponM00", "camp_maintab_03", "I_Magic02", "I_Magic04", "I_Magic08", "I_Magic10", "I_Magic13", "I_Magic16", "I_Drug03", "I_WeaponH00", "I_WeaponE00", "I_WeaponD00", "I_WeaponI00", "I_CookB00", "I_Item08", "I_ToolF01", "I_Acce00", "I_ToolG01", "I_Shose00", "I_Item03", "I_Recipe00"};
    private static int in(String[] names, String n) { if (!n.isEmpty()) for (int i = 0; i < names.length; i++) if (("|" + names[i] + "|").contains("|" + n + "|")) return i; return -1; }
    private static final String[] SEASON = {"Spring", "Summer", "Autumn", "Winter"}, WEEK = {"Holiday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday"};

    State s = new State();
    boolean held;                       // a finger is on the menu button
    final float[] button = new float[4], mapBox = new float[4];
    private final State now = new State();  // the last date, health and place, kept while the game does not show them
    private float w, h, u, dark = 1, hp = 1, rp = 1, money, fade = 1;
    private String map = "";
    private long last, ms, seen;
    private boolean slides, lively;
    private float card, pop = 1, wake, coin, shine, hurt, oldHp = 1, hm; private String shown = ""; private State c = new State(); private int minute = -1; private float tick = 1, coinTo = -1;
    private final Map<Integer, float[]> marks = new HashMap<>();  // face -> place on the map, gliding behind the game, and how visible it is

    private static int alpha(int c, float a) { return c & 0xffffff | Math.round((c >>> 24) * Math.max(0, Math.min(1, a))) << 24; }
    private static int mix(int a, int b, float t) { int o = 0; for (int i = 0; i < 32; i += 8) o |= Math.round((a >>> i & 255) + ((b >>> i & 255) - (a >>> i & 255)) * t) << i; return o; }
    private static float glide(float v, float to, float step) { return v < to ? Math.min(to, v + step) : Math.max(to, v - step); }
    private static float ease(float v) { return v * v * (3 - 2 * v); }

    /** True while something moves, so that the screen has to be drawn again soon */
    boolean moving() { return true; }
    /** True while something moves fast; otherwise fewer pictures a second are enough */
    boolean lively() { return lively; }
    /** Touch does nothing while the screen is dark */
    boolean usable() { return dark < 0.5f; }

    void draw(Gfx g, float w, float h, long ms) {
        this.w = w; this.h = h; this.ms = ms;
        float step = last == 0 ? 1 : Math.min(100, ms - last) / 1000f; last = ms;
        // a menu hides the bottom screen's map: the last one stays
        if (s.scene.equals("menu")) { if (s.people.isEmpty()) s.people.addAll(now.people); if (s.map.isEmpty()) { s.map = now.map; s.tiles.clear(); s.tiles.addAll(now.tiles); } }
        else if (s.scene.equals("field") || s.scene.equals("talk")) { now.map = s.map; if (!s.people.isEmpty()) { now.people.clear(); now.people.addAll(s.people); } now.tiles.clear(); now.tiles.addAll(s.tiles); }
        boolean off = s.scene.equals("off"); if (!off) seen = ms;  // between two places the game has no scene for a moment; that is not the title yet
        boolean calm = off && (ms - seen > 600 || !now.known()) || s.scene.equals("event") || s.scene.equals("movie") || !s.known() && !now.known(), talk = !calm && s.scene.equals("talk");
        if (s.known()) { now.season = s.season; now.year = s.year; now.day = s.day; now.hour = s.hour; now.minute = s.minute; now.week = s.week; if (s.weather >= 0) now.weather = s.weather; }
        if (off && dark >= 1) { now.day = 0; now.season = -1; now.money = -1; }
        if (s.money >= 0) now.money = s.money;
        if (!s.place.isEmpty()) now.place = s.place;
        if (s.level > 0) now.level = s.level;
        boolean open = !calm && s.scene.equals("menu") && s.page > 0; if (open) choose();
        lively = false; card = move(card, open ? 1 : 0, step * 4); pop = move(pop, 1, step * 4.5f); wake = calm ? 0 : move(wake, 1, step * 1.5f); coin = move(coin, 0, step * 1.2f); hurt = move(hurt, 0, step * 1.5f); tick = move(tick, 1, step * 4);
        if (now.money != coinTo) { if (coinTo >= 0 && now.money >= 0) coin = 1; coinTo = now.money; } if (s.hp / 1000f < oldHp - 0.004f) hurt = 1; oldHp = s.hp / 1000f; if (now.minute != minute) { minute = now.minute; tick = 0; }
        dark = glide(dark, calm ? 1 : talk ? 0.45f : 0, step * 1.8f);
        slides = false;
        hp = follow(hp, s.hp / 1000f, step, 0.002f); rp = follow(rp, s.rp / 1000f, step, 0.002f); money = follow(money, Math.max(0, now.money), step, 0.5f);
        float d = ease(dark);
        g.box(0, 0, w, h, 0, 0xff07090f, 0xff040509);
        if (d < 1) {
            // the map keeps the shape of the game's own frame; the other things stand beside, above or below it
            float f = w >= h ? w * 0.66f > h * 0.97f ? h : Math.min(w * 0.74f, h * 0.87f) : Math.min(w, h * 0.68f), top = w >= h ? h - f : 0;
            u = f / 480;
            g.box(0, 0, w, h, 0, INK1, INK2);
            float o = ease(card), in = 0.94f + 0.06f * late(0);
            if (o < 1) { g.clip(0, top, f, h - top); g.push(0, 0, 0, 1, 0, 0, late(0) * (1 - o)); mapPanel(g, 0, top, f, step); g.pop(); g.unclip(); }
            if (o > 0) { g.push(0, (1 - o) * 46 * u, 0, 1, 0, 0, o); card(g, 0, top, f); g.pop(); }
            if (top > 0.5f) bar(g, 0, 0, w, top);
            if (w >= h) side(g, f, top, w - f, f, top < 40 * u); else side(g, 0, f, w, h - f, true);
        }
        if (d > 0) night(g, d);
    }
    private float move(float v, float to, float step) { if (v == to) return v; lively = true; return glide(v, to, step); }
    /** Comes in a little after the things before it: 0 to 1 */
    private float late(int n) { return ease(Math.max(0, Math.min(1, wake * 1.8f - n * 0.18f))); }
    private float follow(float v, float to, float step, float stop) {
        if (Math.abs(to - v) <= stop) return to;
        slides = true; return v + (to - v) * Math.min(1, step * 7);
    }

    /** Title screen, films and cutscenes: the game's logo in soft light, dark enough to keep the eyes on the game */
    private void night(Gfx g, float d) {
        g.box(0, 0, w, h, 0, alpha(0xff0b0e1a, d), alpha(0xff04050a, d));
        if (s.scene.equals("talk")) return;  // only dimmed
        boolean title = s.scene.equals("off") || s.scene.equals("movie"); float t = (ms % 3600000) / 1000f, m = Math.min(w, h), v = m / 480, cx = w / 2, cy = h * 0.47f; title(title);
        float on = 0.34f + 0.66f * bright, breath = 0.5f + 0.5f * (float) Math.sin(t * 0.7f); g.push(0, 0, 0, 1, 0, 0, d);
        g.glow(cx, cy, w * 0.62f, m * (0.46f + 0.03f * breath), alpha(0xff2f6f8a, 0.40f * on)); g.glow(cx + w * 0.16f, cy - m * 0.1f, w * 0.3f, m * 0.28f, alpha(0xffe0a050, (0.13f + 0.07f * breath) * on));
        motes(g, t, v, on, false);
        Pic p = g.pic("ui_titlelogo_eng");
        if (p != null) {
            float pw = p.r - p.l, ph = p.b - p.t, k = Math.min(w * 0.80f / pw, h * 0.5f / ph) * (1 + 0.008f * breath), iw = pw * k, ih = ph * k, x = cx - iw / 2, y = cy - ih / 2 + (float) Math.sin(t * 0.5f) * 4 * v;
            g.image(p, p.l, p.t, p.r, p.b, x, y, iw, ih, 0.26f + 0.62f * bright);
            float sw = t % 7 / 2.2f * 1.5f - 0.25f;  // a light passes over the letters
            if (sw < 1.25f) { int n = 22; for (int i = 0; i < n; i++) { float q = (i + 0.5f) / n * 0.26f - 0.13f, a0 = sw + q; if (a0 < 0 || a0 + 0.26f / n > 1) continue; float z = 0.26f / n; g.image(p, p.l + pw * a0, p.t, p.l + pw * (a0 + z), p.b, x + iw * a0, y, iw * z, ih, (0.25f + 0.35f * bright) * (float) Math.pow(Math.cos(q / 0.13f * Math.PI / 2), 2)); } }
            float ly = cy + ih / 2 + 22 * v, lw = iw * 0.36f; for (int i = 0; i < 2; i++) for (int j = 0; j < 12; j++) g.box(cx + (i == 0 ? -1 : 1) * (14 * v + lw * j / 12) - (i == 0 ? lw / 12 : 0), ly, lw / 12, 1.2f * v, 0, alpha(0xffe9d8a0, 0.55f * on * (1 - j / 12f)), alpha(0xffe9d8a0, 0.55f * on * (1 - j / 12f)));
            g.push(0, 0, 45 + t * 12, 1, cx, ly, 1); g.box(cx - 4 * v, ly - 4 * v, 8 * v, 8 * v, 1 * v, alpha(0xfff6e6b4, 0.8f * on), alpha(0xffc99a4a, 0.8f * on)); g.pop();
        }
        motes(g, t + 40, v, on, true);
        g.pop();
    }
    private float bright = 1;
    private void title(boolean on) { bright = glide(bright, on ? 1 : 0, 0.02f); }
    /** Petals and points of light drifting through the dark */
    private void motes(Gfx g, float t, float v, float on, boolean near) {
        int n = near ? 9 : 20;
        for (int i = 0; i < n; i++) {
            float a = frac(i * 0.6180f + 0.19f), b = frac(i * 0.7549f + 0.41f), c = frac(i * 0.5698f + 0.77f), sway = (float) Math.sin(t * (0.3 + 0.5 * c) + i * 1.9);
            if (near) { float f = frac(b + t * (0.022f + 0.02f * c)), x = w * frac(a + 0.16f * f) + sway * 22 * v, y = -20 * v + (h + 40 * v) * f; g.leaf(x, y, (11 + 6 * c) * v, (6 + 3 * c) * v, t * 34 * (c + 0.4f) + i * 47, alpha(c < 0.5 ? 0xffffb7d2 : 0xffffe0ea, 0.42f * on)); }
            else { float f = frac(b - t * (0.008f + 0.014f * c) + 1000), x = w * a + sway * 16 * v, y = h * f, l = 0.35f + 0.65f * (0.5f + 0.5f * (float) Math.sin(t * (0.8 + c) + i * 2.3)); g.glow(x, y, (7 + 8 * c) * v, (7 + 8 * c) * v, alpha(0xffffe6a0, 0.35f * l * on)); g.dot(x, y, (0.9f + 0.9f * c) * v, alpha(0xfffff6d8, 0.75f * l * on)); }
        }
    }

    // ---- the card that explains what the menu's cursor is on
    private static final String[][] PAGES = {{"Bag", "Your tools, weapons and everything you picked up. Move to an item to read about it.", "camp_maintab_01"}, {"Skills", "Everything you practise gets better with use.", "camp_maintab_03"}, {"Party", "The friends and monsters that travel with you.", "camp_maintab_05"},
        {"Friendship", "The people you know and how close you are.", "camp_maintab_07"}, {"Settings", "Change how the game plays.", "camp_maintab_09"}, {"Fridge", "Food stays fresh in here.", "I_CookB00"}, {"Storage", "Room for the things you don't carry.", "I_Other02"}, {"Bookshelf", "Your books.", "I_Magic00"}, {"Shipping", "Everything you have shipped so far.", "I_Crop00"}, {"Requests", "People around town could use some help.", "I_Present08"},
        {"Calendar", "Festivals and birthdays.", "icon_season01_00"}, {"Monster barn", "The monsters that live with you.", "I_ToolB00"}, {"Shop", "Move to an item to read about it.", "I_Seed00"}, {"Crafting", "Make something new or improve what you have.", "I_WeaponD00"}, {"Diary", "Write down your story so far.", "I_Magic00"}};
    private static int page(int scene) { return scene == 5 || scene == 6 ? 14 : scene <= 10 ? 0 : scene <= 12 ? 1 : scene <= 14 ? 2 : scene == 15 ? 3 : scene == 16 ? 4 : scene >= 17 && scene <= 24 ? scene - 12 : 13; }
    /** A page that the Start button does not close: it needs the button that goes back */
    boolean foreign() { return s.scene.equals("menu") && s.page != 0 && (s.page < 7 || s.page > 16); }
    private void choose() {
        String k = s.page + "/" + s.name + "/" + s.item + "/" + s.row + "/" + s.info; if (!k.equals(shown)) { pop = 0; shown = k; }
        c = s;
    }
    private void card(Gfx g, float x, float y, float f) {
        float m = 12 * u, t = (ms % 3600000) / 1000f, e = 1 - pop, slide = e * e * 26 * u, see = ease(pop); int pg = page(c.page); String[] about = PAGES[pg];
        float bx = x + m, by = y + m, bw = f - 1.5f * m, bh = f - 2 * m;
        // the window: dark frame, parchment, coloured head, like the game's own
        g.box(bx, by + 4 * u, bw, bh, 14 * u, 0x70000000, 0x70000000); g.box(bx, by, bw, bh, 14 * u, 0xfff8f1da, 0xffe9dcb4); int[] hc = {0xff1c7f9c, 0xff2a8a5c, 0xff3f78b4, 0xffb4485e, 0xff7d5aa4, 0xff3f78b4, 0xff9a6a3c, 0xff6a5a9c, 0xff2a8a5c, 0xffb0622c, 0xffb4485e, 0xff2a8a5c, 0xff1c7f9c, 0xffb0622c, 0xff9c3040};
        float hh = 124 * u; g.clip(bx, by, bw, hh); g.box(bx, by, bw, hh + 20 * u, 14 * u, mix(hc[pg], 0xffffffff, 0.12f), mix(hc[pg], 0xff000000, 0.38f));
        for (int i = 0; i < 9; i++) { float q = frac(i * 0.618f), z = frac(i * 0.754f + t * (0.02f + 0.02f * q)); g.leaf(bx + bw * z, by + hh * q + (float) Math.sin(t * 0.6 + i) * 8 * u, (40 + 40 * q) * u, (40 + 40 * q) * u, 0, 0x0effffff); }
        g.unclip(); g.box(bx, by + hh, bw, 3 * u, 0, 0xffe9c46a, 0xffa8782c); g.box(bx, by + hh + 3 * u, bw, 8 * u, 0, 0x38000000, 0x00000000);
        g.frame(bx, by, bw, bh, 14 * u, 3 * u, 0xff3b2430); g.frame(bx + 4 * u, by + 4 * u, bw - 8 * u, bh - 8 * u, 11 * u, 1.2f * u, 0x90e9c46a);
        boolean thing = !c.name.isEmpty(), people = pg == 3; String name = thing ? c.name : !c.row.isEmpty() ? c.row : about[0], info = c.info.isEmpty() ? about[1] : c.info; int who = in(PEOPLE, c.row), skill = in(SKILLS, c.row);
        info = join(info); if (pg == 4) info = info.replace("_", "L").replace("~", "R");  // the game draws its button pictures for these
        String art = thing && !c.item.isEmpty() ? c.item : people && who >= 0 ? String.format(Locale.ROOT, "face_npc%02d", who + 1) : pg == 1 && skill >= 0 ? SKILL_PIC[skill] : about[2];
        // the picture stands on a medal and jumps when it changes
        float r = 47 * u, cx = bx + 18 * u + r, cy = by + hh / 2 + 1 * u, spring = 1 + (float) Math.sin(pop * Math.PI * 1.6) * 0.22f * (1 - pop), bob = (float) Math.sin(t * 2) * 2.2f * u;
        g.glow(cx, cy, r * 1.55f, r * 1.55f, alpha(0xfffff0b0, 0.45f + 0.15f * (float) Math.sin(t * 1.6)));
        for (int i = 0; i < 8; i++) { g.push(0, 0, i * 45 + t * 9, 1, cx, cy, 1); g.leaf(cx, cy - r - 2 * u, 5 * u, 9 * u, 0, 0xc0f0d080); g.pop(); }
        g.dot(cx, cy + 2 * u, r + 2 * u, 0x60000000); g.dot(cx, cy, r + 1.5f * u, 0xffe9c46a); g.dot(cx, cy, r - 1.5f * u, 0xff8a5a1c); g.dot(cx, cy, r - 3 * u, 0xfffdf3d0); g.glow(cx, cy - r * 0.2f, r * 0.95f, r * 0.95f, 0xa0ffffff);
        Pic p = g.pic(art); if (p != null) { float z = r * (art.startsWith("camp") ? 1.72f : 1.56f); g.push(0, bob - (float) Math.sin(pop * Math.PI) * 9 * u * (1 - pop), (1 - pop) * -10, (0.72f + 0.28f * see) * spring, cx, cy, Math.min(1, pop * 2.5f)); fit(g, p, cx - z / 2, cy - z / 2, z, z, 1); g.pop(); }
        for (int i = 0; i < 6 && pop < 1; i++) { float q = (float) (i * Math.PI / 3 + 0.4), z = r * (0.9f + 0.7f * see); g.dot(cx + (float) Math.cos(q) * z, cy + (float) Math.sin(q) * z, 3.4f * u * (1 - pop), alpha(0xfffff2b8, 1 - pop)); }
        float tx = cx + r + 20 * u, tw = bx + bw - 14 * u - tx; g.push(slide, 0, 0, 1, 0, 0, see); float ns = 31 * u; List<String> nl = wrap(g, name, tw, ns, true); while (nl.size() > 1 && ns > 21 * u) { ns -= u; nl = wrap(g, name, tw, ns, true); } if (nl.size() > 2) nl = nl.subList(0, 2);
        boolean sub = !name.equals(about[0]); float ny = by + hh / 2 - (nl.size() - 1) * ns * 0.55f + ns * 0.35f + (sub ? 8 * u : 0); if (sub) g.text(about[0].toUpperCase(Locale.ROOT), tx, ny - ns * 0.95f - 2 * u, 14 * u, true, 0, 0xffffe3a0);
        for (String l : nl) { g.text(l, tx, ny + 1.6f * u, ns, true, 0, 0x80000000); g.text(l, tx, ny, ns, true, 0, CREAM); ny += ns * 1.1f; } g.pop();
        // the picture once more, large and faint on the parchment
        if (p != null && !art.startsWith("camp")) { float z = Math.min(bw, bh - hh) * 0.78f; g.clip(bx + 5 * u, by + hh + 4 * u, bw - 10 * u, bh - hh - 10 * u); g.push(0, (1 - see) * 30 * u + bob, -9 + (float) Math.sin(t * 0.5) * 2, 1, bx + bw * 0.72f, by + bh * 0.66f, see); fit(g, p, bx + bw * 0.72f - z / 2, by + bh * 0.66f - z / 2, z, z, 0.13f); g.pop(); g.unclip(); }
        // what it is
        float ix = bx + 20 * u, iw = bw - 40 * u, iy = by + hh + 20 * u, end = by + bh - 14 * u; List<String[]> chips = new ArrayList<>(); List<String> lines = new ArrayList<>(); if (thing) facts(c.facts, chips, lines);
        int[][] pw = pg == 0 && !c.power.isEmpty() ? new int[][]{numbers(c.power), c.then.isEmpty() ? null : numbers(c.then)} : null; if (pw != null && (pw[0].length != 7 || pw[1] != null && pw[1].length != 7)) pw = null;
        float ph = pw == null ? 0 : 84 * u, room = end - iy - ph, size = 21 * u; List<String> tl = wrap(g, info, iw, size, false); float ch = chips(g, chips, ix, 0, iw, false) + lines.size() * 20 * u;
        while (size > 13 * u && tl.size() * size * 1.32f + ch + 12 * u > room) { size -= u; tl = wrap(g, info, iw, size, false); }
        for (int i = 0; i < tl.size(); i++) { float a = ease(Math.max(0, Math.min(1, pop * 2.2f - i * 0.22f))); iy += size * 1.32f; g.push((1 - a) * 18 * u, 0, 0, 1, 0, 0, a); g.text(tl.get(i), ix, iy - size * 0.3f, size, false, 0, 0xff3a2a22); g.pop(); }
        iy += 12 * u; g.push(0, slide * 0.6f, 0, 1, 0, 0, see); if (!chips.isEmpty()) iy += chips(g, chips, ix, iy, iw, true); for (String l : lines) { iy += 20 * u; g.text(l, ix, iy - 4 * u, 16 * u, true, 0, 0xff2b6f54); } g.pop();
        if (pw != null) powers(g, pw, ix, end - ph + 8 * u, iw, ph - 8 * u);
    }
    /** The DS broke the lines to its own width; only breaks after a whole sentence stay */
    private static String join(String v) {
        StringBuilder o = new StringBuilder();
        for (int i = 0; i < v.length(); i++) { char ch = v.charAt(i); if (ch != '\n') { o.append(ch); continue; } char b = i > 0 ? v.charAt(i - 1) : ' '; if (".!?\u3002\uff01\uff1f\n".indexOf(b) >= 0) o.append('\n'); else if (b < 0x2e80 || b >= 0xac00 && b < 0xd7a4) o.append(' '); }
        return o.toString();
    }
    /** Lines that fit; also breaks between characters for languages without spaces */
    private static List<String> wrap(Gfx g, String s, float w, float size, boolean bold) {
        List<String> o = new ArrayList<>(); StringBuilder l = new StringBuilder(); int gap = -1;
        for (int i = 0; i < s.length(); i++) {
            char ch = s.charAt(i); if (ch == '\n') { o.add(l.toString()); l.setLength(0); gap = -1; continue; } if (ch == ' ') gap = l.length(); else if (ch > 0x2e80) gap = -2;
            l.append(ch); if (g.width(l.toString(), size, bold) <= w || l.length() < 2) continue;
            int at = gap > 0 ? gap : l.length() - 1; o.add(l.substring(0, at)); String rest = l.substring(at).trim(); l.setLength(0); l.append(rest); gap = -1;
        }
        if (l.length() > 0) o.add(l.toString()); return o;
    }
    /** "[Hoe] [Lv.] 1 [Sell] 240G": what stands between the game's bracket signs is a title, the text after it belongs to it */
    private static void facts(String v, List<String[]> chips, List<String> lines) {
        for (String l : v.split("\n")) {
            l = l.replace('\u00a0', ' ').trim(); if (l.isEmpty()) continue; if (l.indexOf('\ue006') < 0) { lines.add(l); continue; }
            for (String q : l.split("\ue006")) { int e = q.indexOf('\ue008'); if (e < 0) { if (!q.trim().isEmpty()) lines.add(q.trim()); continue; } chips.add(new String[]{q.substring(0, e).trim(), q.substring(e + 1).trim()}); }
        }
    }
    private float chips(Gfx g, List<String[]> l, float x, float y, float w, boolean draw) {
        if (l.isEmpty()) return 0; float px = x, py = y, h = 27 * u, z = 15 * u;
        for (String[] q : l) {
            float a = g.width(q[0], z, true) + 16 * u, b = q[1].isEmpty() ? 0 : g.width(q[1], z, true) + 14 * u; if (px > x && px + a + b > x + w) { px = x; py += h + 6 * u; }
            if (draw) { g.box(px, py, a + b, h, 7 * u, 0xfffffaf0, 0xffefe2c0); g.box(px, py, a, h, 7 * u, 0xff3a7f92, 0xff235a6c); if (b > 0) g.box(px + a - 8 * u, py, 8 * u, h, 0, 0xff3a7f92, 0xff235a6c); g.frame(px, py, a + b, h, 7 * u, 1.2f * u, 0xff6b4a34); g.text(q[0], px + 8 * u, py + 19 * u, z, true, 0, CREAM); g.text(q[1], px + a + 6 * u, py + 19 * u, z, true, 0, 0xff3a2a22); }
            px += a + b + 7 * u;
        }
        return py - y + h + 8 * u;
    }
    private static int[] numbers(String s) { java.util.regex.Matcher m = java.util.regex.Pattern.compile("-?\\d+").matcher(s); int[] o = new int[16]; int n = 0; while (m.find() && n < 16) o[n++] = Integer.parseInt(m.group()); return java.util.Arrays.copyOf(o, n); }
    private static final String[] POWER = {"ATK", "DEF", "M.ATK", "M.DEF", "STR", "VIT", "INT"};
    /** The player's values, and what the chosen equipment would make of them */
    private void powers(Gfx g, int[][] v, float x, float y, float w, float h) {
        float b = (w - 6 * 5 * u) / 7, beat = 0.5f + 0.5f * (float) Math.sin(ms / 260.0);
        for (int i = 0; i < 7; i++) {
            int d = v[1] == null ? 0 : v[1][i] - v[0][i]; float px = x + i * (b + 5 * u), up = ease(Math.max(0, Math.min(1, card * 2 - i * 0.14f))); int c1 = d > 0 ? 0xff3fa66a : d < 0 ? 0xffc2483f : 0xff3a5d74, c2 = mix(c1, 0xff000000, 0.4f);
            g.push(0, (1 - up) * 12 * u, 0, 1, 0, 0, up); if (d != 0) g.glow(px + b / 2, y + h / 2, b * 0.8f, h * 0.75f, alpha(d > 0 ? 0xff8dffb0 : 0xffff9a88, 0.25f + 0.3f * beat));
            g.box(px, y, b, h, 8 * u, c1, c2); g.frame(px, y, b, h, 8 * u, 1.4f * u, SILVER); float z = 13.5f * u; while (g.width(POWER[i], z, true) > b - 6 * u) z -= 0.5f * u; g.text(POWER[i], px + b / 2, y + 19 * u, z, true, 1, 0xffffe3a0);
            g.text(String.valueOf(v[1] == null ? v[0][i] : v[1][i]), px + b / 2, y + 45 * u, 24 * u, true, 1, CREAM); if (d != 0) g.text((d > 0 ? "\u25b2" : "\u25bc") + Math.abs(d), px + b / 2, y + 65 * u + (d > 0 ? -1 : 1) * beat * 1.5f * u, 14 * u, true, 1, d > 0 ? 0xffc8ffd8 : 0xffffd0c8); g.pop();
        }
    }

    /** How dark it is outside: 0 by day, 1 at night */
    private float nightTime() { float t = now.hour + now.minute / 60f; return t < 5 ? 1 : t < 7 ? (7 - t) / 2 : t < 17 ? 0 : t < 20 ? (t - 17) / 3 : 1; }

    private void mapPanel(Gfx g, float x0, float y0, float f, float step) {
        Pic b = g.pic("bg_map_03_01"); if (b == null) return;
        float k = f / (b.b - b.t), ox = x0 + (f - (b.r - b.l) * k) / 2 - b.l * k, oy = y0 - b.t * k;  // the frame, never stretched
        g.image(b, b.l, b.t, b.r, b.b, ox + b.l * k, oy + b.t * k, (b.r - b.l) * k, (b.b - b.t) * k, 1);
        float ix = ox + 48 * k, iy = oy + 44 * k, iw = 640 * k, ih = 574 * k;
        mapBox[0] = ix; mapBox[1] = iy; mapBox[2] = iw; mapBox[3] = ih;
        float n = nightTime(); if (n > 0) g.box(x0, y0, f, oy + 650 * k - y0, 0, alpha(0x78101c48, n), alpha(0x601a2a58, n));
        if (!s.map.equals(map)) { map = s.map; fade = 0; marks.clear(); }
        if (fade < 1) { fade = glide(fade, 1, step * 3); slides = true; }
        sky(g, ix, iy, iw, ih);
        Pic m = map.isEmpty() ? null : g.pic(map);
        if (m != null && m.r > m.l) {
            // the part that is drawn on fills the frame. The DS screen is a quarter of the picture's size, markers use its positions
            float pad = 16 * k, q = Math.min(Math.min((iw - 2 * pad) / (m.r - m.l), (ih - 2 * pad) / (m.b - m.t)), 1.35f * k), mx = ix + iw / 2 - (m.l + m.r) / 2 * q, my = iy + ih / 2 - (m.t + m.b) / 2 * q;
            float a = ease(fade); if (fade < 1) lively = true; g.push(0, (1 - a) * 14 * u, 0, 0.9f + 0.1f * a, ix + iw / 2, iy + ih / 2, 1); g.image(m, m.l, m.t, m.r, m.b, mx + m.l * q, my + m.t * q, (m.r - m.l) * q, (m.b - m.t) * q, a * (1 - 0.12f * n)); g.pop(); air(g, ix, iy, iw, ih, n, a);
            people(g, mx, my, 4 * q, step, a);
        } else if (map.isEmpty() && !s.tiles.isEmpty()) {
            int l = 999, t = 999, r = 0, e = 0; for (int[] i : s.tiles) { l = Math.min(l, i[1]); t = Math.min(t, i[2]); r = Math.max(r, i[1] + 1); e = Math.max(e, i[2] + 1); }
            float pad = 24 * k, q = Math.min(Math.min((iw - 2 * pad) / (r - l), (ih - 2 * pad) / (e - t)), 46 * k), mx = ix + iw / 2 - (l + r) / 2f * q, my = iy + ih / 2 - (t + e) / 2f * q;
            for (int[] i : s.tiles) { Pic p = g.pic(String.format(Locale.ROOT, "bg_map_dungF_%02d", i[0])); if (p != null) g.image(p, 0, 0, p.w, p.h, mx + i[1] * q, my + i[2] * q, q + 0.5f, q + 0.5f, 1); }
            people(g, mx, my, q / 8, step, 1);
        } else if (map.isEmpty()) g.text("There is no map for this place", ix + iw / 2, iy + ih / 2, 17 * u, false, 1, 0xb0204050);
        String p = now.place; float size = 25 * u; while (size > 12 * u && g.width(p, size, true) > f * 0.9f) size -= u;
        float py = oy + 692 * k + size * 0.36f; g.text(p, x0 + f / 2, py + 1.5f * u, size, true, 1, 0x80000000); g.text(p, x0 + f / 2, py, size, true, 1, CREAM);
    }

    /** Shadows of clouds wander over the map by day, fireflies glow at night */
    private void air(Gfx g, float x, float y, float w, float h, float n, float a) {
        float t = (ms % 3600000) / 1000f; g.clip(x, y, w, h);
        if (n > 0) for (int i = 0; i < 11; i++) { float q = frac(i * 0.618f), z = frac(i * 0.754f), l = 0.5f + 0.5f * (float) Math.sin(t * (1 + z) + i * 2.1), px = x + w * (0.06f + 0.88f * q) + (float) Math.sin(t * 0.4 + i * 1.3) * 22 * u, py = y + h * (0.08f + 0.84f * z) + (float) Math.cos(t * 0.33 + i * 1.9) * 16 * u; g.glow(px, py, 13 * u, 13 * u, alpha(0xffe9ff8c, 0.55f * l * n * a)); g.dot(px, py, 1.8f * u, alpha(0xfffbffd8, l * n * a)); }
        g.unclip();
    }
    /** Petals, leaves, rain or snow drift behind the map, as the season and the weather ask */
    private void sky(Gfx g, float x, float y, float w, float h) {
        int wt = now.weather; boolean rain = wt == 1 || wt == 4 || wt == 6 || wt == 9, snow = wt == 2 || wt == 7 || wt == 10;
        int n = rain ? 40 : snow ? 46 : 16; float t = (ms % 3600000) / 1000f; slides = true; g.clip(x, y, w, h);
        for (int i = 0; i < n; i++) {
            float a = frac(i * 0.6180f + 0.13f), b = frac(i * 0.7549f + 0.37f), c = frac(i * 0.5698f + 0.71f), fall = frac(b + t * (rain ? 0.9f + c * 0.4f : snow ? 0.05f + c * 0.05f : 0.025f + c * 0.03f));
            float sway = (float) Math.sin(t * (0.5 + c) + i * 1.7), px = x + w * frac(a + (rain ? -0.08f * fall : 0.05f * fall)) + (rain ? 0 : sway * 12 * u), py = y - 12 * u + (h + 24 * u) * fall;
            if (rain) g.leaf(px, py, 1.6f * u, (13 + 7 * c) * u, 6, 0x66d8f0ff);
            else if (snow) g.dot(px, py, (1.6f + 2.2f * c) * u, 0x90ffffff);
            else if (now.season == 0) g.leaf(px, py, (7 + 3 * c) * u, (4.5f + 2 * c) * u, t * 40 * (c + 0.3f) + i * 50, c < 0.5 ? 0x90ffc4da : 0x90ffe3ee);
            else if (now.season == 1) g.dot(px, y + y + h - py, (1.5f + 1.8f * c) * u, alpha(0xc0fff6b0, 0.45f + 0.45f * sway));
            else if (now.season == 2) g.leaf(px, py, (9 + 3 * c) * u, (4.5f + 2 * c) * u, t * 55 * (c + 0.3f) + i * 50, c < 0.4 ? 0x90d9742a : c < 0.7 ? 0x90c94a30 : 0x90e6b040);
            else g.dot(px, py, (1.2f + 1.6f * c) * u, 0x70ffffff);
        }
        g.unclip();
    }
    private static float frac(float v) { return v - (float) Math.floor(v); }

    private void people(Gfx g, float ox, float oy, float q, float step, float a) {
        int n = s.people.size(); float[][] at = new float[n][]; float[] px = new float[n], py = new float[n], pr = new float[n]; int me = -1;
        for (int i = 0; i < n; i++) {
            Dot d = s.people.get(i); float[] m = marks.get(d.face);
            if (m == null) marks.put(d.face, m = new float[]{d.x, d.y, 0});
            if (Math.hypot(d.x - m[0], d.y - m[1]) > 45) { m[0] = d.x; m[1] = d.y; m[2] = 0; }  // went somewhere else: appears there
            m[0] = follow(m[0], d.x, step, 0.05f); m[1] = follow(m[1], d.y, step, 0.05f); if (m[2] < 1) { m[2] = glide(m[2], 1, step * 4); slides = true; }
            at[i] = m; if (d.face < 2) me = i; pr[i] = (d.face < 2 ? 21 : 17) * u; px[i] = ox + m[0] * q; py[i] = oy + m[1] * q;
        }
        // people in the same place are pushed apart, so that every face can be seen; the player stays where they are
        for (int turn = 0; turn < 20; turn++) for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) {
            float dx = px[j] - px[i], dy = py[j] - py[i], want = (pr[i] + pr[j]) * 0.9f, far = (float) Math.hypot(dx, dy); if (far >= want) continue;
            if (far < 0.01f) { dx = (float) Math.cos(i * 2.4 + j); dy = (float) Math.sin(i * 2.4 + j); far = 1; }
            float push = (want - Math.min(far, want)) / far, pi = i == me ? 0 : j == me ? 1 : 0.5f; px[i] -= dx * push * pi; py[i] -= dy * push * pi; px[j] += dx * push * (1 - pi); py[j] += dy * push * (1 - pi);
        }
        for (int i = 0; i < n; i++) if (i != me) face(g, s.people.get(i).face, px[i], py[i] - 2.6f * u * (float) Math.abs(Math.sin(ms / 420.0 + s.people.get(i).face * 1.3)), pr[i], a * ease(at[i][2]), false);
        if (me >= 0) face(g, s.people.get(me).face, px[me], py[me], pr[me], a, true);
    }
    private void face(Gfx g, int cell, float x, float y, float r, float a, boolean me) {
        x = Math.max(mapBox[0] + r, Math.min(mapBox[0] + mapBox[2] - r, x)); y = Math.max(mapBox[1] + r, Math.min(mapBox[1] + mapBox[3] - r, y));
        if (me) { float beat = 0.5f + 0.5f * (float) Math.sin(ms / 300.0); g.dot(x, y, r + (3 + 6 * beat) * u, alpha(0x80ffd75a, a * (1 - 0.7f * beat))); }
        g.dot(x, y + 2 * u, r + 1.5f * u, alpha(0x50102030, a)); g.dot(x, y, r, alpha(me ? 0xffd8483c : 0xff2c7f96, a)); g.dot(x, y, r - 2.2f * u, alpha(me ? 0xfffff3cf : 0xffeefaf4, a));
        Pic p = g.pic(String.format(Locale.ROOT, "map_face01_%02d", cell)); if (p == null) return;
        fit(g, p, x - r * 0.95f, y - r * 0.95f, r * 1.9f, r * 1.9f, a);
    }
    /** The drawn part of a picture inside a box, never stretched */
    private static void fit(Gfx g, Pic p, float x, float y, float w, float h, float a) {
        float pw = p.r - p.l, ph = p.b - p.t, k = Math.min(w / pw, h / ph); g.image(p, p.l, p.t, p.r, p.b, x + (w - pw * k) / 2, y + (h - ph * k) / 2, pw * k, ph * k, a);
    }

    private String half() { return now.hour < 12 ? "AM" : "PM"; }
    private Pic weather() { return now.weather < 0 ? null : g0.pic(String.format(Locale.ROOT, "icon_weather%02d", now.weather + 1)); }
    private Gfx g0;

    /** A plate in the style of the game's clock bar: red between silver lines */
    private void plate(Gfx g, float x, float y, float w, float h, int c1, int c2) {
        float r = 9 * u; g.box(x, y + 3 * u, w, h, r, 0x60000000, 0x60000000); g.box(x, y, w, h, r, c1, c2); g.box(x + 2 * u, y + 2 * u, w - 4 * u, h * 0.42f, r - 2 * u, 0x2cffffff, 0x06ffffff);
        float gl = frac(ms % 3600000 / 9000f - x / this.w * 0.18f - y / this.h * 0.14f) * 5.2f - 0.3f; if (gl < 1.3f) { g.clip(x + 2 * u, y + 2 * u, w - 4 * u, h - 4 * u); g.glow(x + w * gl, y + h * 0.4f, 46 * u, h * 1.1f, 0x58ffffff); g.unclip(); }
        g.frame(x, y, w, h, r, 2 * u, SILVER); g.frame(x + 3.4f * u, y + 3.4f * u, w - 6.8f * u, h - 6.8f * u, r - 3 * u, 0.9f * u, 0x70ffffff);
    }

    /** Date and clock above the map, for screens that are nearly square */
    private void bar(Gfx g, float x, float y, float w, float h) {
        if (h < 40 * u) { g.box(x, y, w, h, 0, WINE1, WINE2); return; }
        g0 = g; float m = 8 * u, c = y + h / 2, i = Math.min(58 * u, h - 2 * m - 10 * u), s1 = Math.min(36 * u, h * 0.4f); plate(g, x + m, y + m, w - 2 * m, h - 2 * m, WINE1, WINE2);
        float tx = x + m + 14 * u; Pic p = g.pic("icon_season0" + (Math.max(0, now.season) + 1) + "_00"); if (p != null) { sway(g, p, tx, c - i / 2, i, 900, 5); tx += i + 10 * u; }
        String day = SEASON[Math.max(0, now.season)] + " " + now.day; g.text(day, tx, c + s1 * 0.36f, s1, true, 0, CREAM); tx += g.width(day, s1, true) + 12 * u;
        if (now.week >= 0 && now.week < 6) g.text(WEEK[now.week], tx, c + s1 * 0.36f, s1 * 0.62f, false, 0, 0xfff0c9c4);
        float rx = x + w - m - 14 * u; p = weather(); if (p != null) { sway(g, p, rx - i, c - i / 2, i, 1300, 7); rx -= i + 10 * u; }
        g.text(half(), rx, c + s1 * 0.36f, s1, true, 2, CREAM); clock(g, rx - g.width(half() + " ", s1, true), c + s1 * 0.36f, s1, 1);
    }

    private void side(Gfx g, float x, float y, float w, float h, boolean date) {
        g0 = g; float m = 12 * u, cw = w - 2 * m, cx = x + m, cy = y + m;
        for (int i = 0; i < 12; i++) { float a = frac(i * 0.618f + 0.2f), b = frac(i * 0.754f + ms % 3600000 / 1000f * (0.010f + 0.012f * a)); g.dot(x + w * a + (float) Math.sin(ms / 1900.0 + i) * 9 * u, y + h + 20 * u - (h + 40 * u) * b, (4 + 13 * frac(i * 0.57f)) * u, 0x12bfeaff); }
        g.box(x, y, 6 * u, h, 0, 0x50000000, 0x50000000);
        // what stands here, with its wish for height; the rest of the space goes between the plates
        boolean qk = quickOn && s.scene.equals("field"); float z = Math.min(1.25f, cw / (190 * u)), hz = Math.min(1.1f, z) * (qk ? 0.82f : 1), dh = date ? 132 * u * z : 0, sh = 128 * u * hz, gh = (qk ? 40 : 46) * u, bh = (qk ? 52 : 62) * u, gap = Math.max(6 * u, Math.min(qk ? 10 * u : 22 * u, (h - 2 * m - dh - sh - gh - bh) / 3));
        float far = 60 * u; if (date) { come(g, 1, far); date(g, cx, cy, cw, dh, z); g.pop(); cy += dh + gap; }
        come(g, 2, far); if (hurt > 0) g.glow(cx + cw / 2, cy + sh / 2, cw * 0.75f, sh * 0.9f, alpha(0xffff4030, 0.7f * hurt)); health(g, cx + (float) Math.sin(hurt * 40) * hurt * 4 * u, cy, cw, sh, hz); g.pop(); cy += sh + gap;
        come(g, 3, far); purse(g, cx, cy, cw, gh); g.pop(); cy += gh + gap;
        float by0 = y + h - m - bh; quickBox[4][2] = 0; if (qk && by0 - gap - cy > 120 * u) { come(g, 4, far); quick(g, cx, cy, cw, by0 - gap - cy); g.pop(); }
        float by = y + h - m - bh; button[0] = cx; button[1] = by; button[2] = cw; button[3] = bh;
        come(g, 5, far); plate(g, cx, by + (held ? 2 * u : 0), cw, bh, held ? 0xff1d5f78 : 0xff3a91a8, held ? 0xff0f3d50 : 0xff17566c);
        g.text(card > 0.5f ? "Close" : "Menu", cx + cw / 2, by + bh / 2 + 9 * u + (held ? 2 * u : 0), 25 * u, true, 1, CREAM); g.pop();
    }
    // ---- the quick buttons, like the item cycler on a handheld's touch screen: the middle uses, up and down change the group, left and right the thing
    static final String[] QUICK = {"Tools", "Abilities", "Items"};
    final float[][] quickBox = new float[5][4];  // up, down, left, right, middle
    boolean quickOn = true; int quickHeld = -1; private final int[] quickSeen = {-1, -1, -1}; private final String[] quickNames = {"", "", ""}; private int quickGroup = 0; private final Pic[] quickPic = new Pic[3]; private float quickPop = 1, quickTurn;
    private void quickState() {
        if (s.quickCat >= 0 && s.quickCat < 3) { if (s.quickCat != quickGroup) { quickTurn = s.quickCat > quickGroup ? 1 : -1; quickGroup = s.quickCat; }
            if (s.quick && s.quickId != quickSeen[quickGroup]) { quickSeen[quickGroup] = s.quickId; quickNames[quickGroup] = s.quickName; quickPop = 0; } }
    }
    int quickGroup() { return quickGroup; }
    boolean quickOpen() { return s.quick; }
    private void quick(Gfx g, float x, float y, float w, float h) {
        quickState(); quickPop = move(quickPop, 1, 0.08f); quickTurn = move(quickTurn, 0, 0.12f);
        float t = (ms % 3600000) / 1000f, a = Math.min(w / 3.05f, (h - 40 * u) / 2.9f), r = a * 0.62f, cx = x + w / 2, cy = y + 20 * u + (h - 40 * u) / 2;
        plate(g, x, y, w, h, INK1, INK2);
        String gname = QUICK[quickGroup]; float gy = y + 17 * u; g.push(quickTurn * -30 * u, 0, 0, 1, 0, 0, 1 - Math.abs(quickTurn)); g.text(gname, cx, gy, 13 * u, true, 1, 0xffffe3a0); g.pop();
        for (int i = 0; i < 3; i++) g.dot(x + 12 * u + i * 8 * u, gy - 4 * u, (i == quickGroup ? 2.8f : 1.9f) * u, i == quickGroup ? 0xffffe3a0 : 0x80ffffff);
        // arrows
        float[][] at = {{cx, cy - a * 0.98f, 0}, {cx, cy + a * 0.98f, 180}, {cx - a * 1.02f, cy, 270}, {cx + a * 1.02f, cy, 90}};
        for (int i = 0; i < 4; i++) {
            float bx = at[i][0], byy = at[i][1], z = a * 0.40f; boolean held = quickHeld == i; quickBox[i][0] = bx - a / 2; quickBox[i][1] = byy - a / 2; quickBox[i][2] = a; quickBox[i][3] = a;
            float nudge = (float) Math.sin(t * 2.4 + i) * 1.2f * u; g.push(0, 0, at[i][2], held ? 0.9f : 1, bx, byy, 1);
            g.dot(bx, byy + nudge, z * 1.18f, held ? 0xff0f3d50 : 0xff1d5f78); g.frame(bx - z * 1.18f, byy + nudge - z * 1.18f, z * 2.36f, z * 2.36f, z * 1.18f, 1.4f * u, SILVER);
            float cyy = byy + nudge + z * 0.18f, L = z * 0.78f, th = z * 0.26f; for (int k = -1; k <= 1; k += 2) { g.push(0, 0, k * 45, 1, bx, cyy, 1); g.box(bx - (k < 0 ? L - th / 2 : th / 2), cyy - th / 2, L, th, th / 2, CREAM, CREAM); g.pop(); }
            g.pop();
        }
        // the middle: what pressing it uses
        boolean held = quickHeld == 4; quickBox[4][0] = cx - r; quickBox[4][1] = cy - r; quickBox[4][2] = 2 * r; quickBox[4][3] = 2 * r;
        float sp = 1 + (float) Math.sin(quickPop * Math.PI * 1.5) * 0.16f * (1 - quickPop), z = held ? 0.92f : 1;
        g.glow(cx, cy, r * 1.6f, r * 1.6f, alpha(0xfffff0b0, 0.30f + 0.12f * (float) Math.sin(t * 1.7)));
        g.push(0, 0, 0, z * sp, cx, cy, 1); g.dot(cx, cy, r + 3 * u, 0xffe9c46a); g.dot(cx, cy, r, 0xff8a5a1c); g.dot(cx, cy, r - 2.4f * u, 0xff23180f);
        int id = quickSeen[quickGroup]; Pic p = id > 0 ? g.pic("quick:" + id) : null; if (p != null) quickPic[quickGroup] = p; else if (quickPic[quickGroup] != null) p = quickPic[quickGroup];  // the one before, until the new one is here
        if (p != null) { g.clip(cx - r * 0.86f, cy - r * 0.86f, r * 1.72f, r * 1.72f); fit(g, p, cx - r * 0.86f, cy - r * 0.86f, r * 1.72f, r * 1.72f, 1); g.unclip(); }
        else { g.text("L1", cx, cy + 8 * u, 22 * u, true, 1, 0x90fdf6e0); }
        g.frame(cx - r, cy - r, 2 * r, 2 * r, r, 2 * u, 0xfff6e6b4); g.pop();
        String nm = quickNames[quickGroup].isEmpty() ? "Tap an arrow" : quickNames[quickGroup]; float ns = 13 * u; while (ns > 11 * u && g.width(nm, ns, true) > w - 16 * u) ns -= 0.5f * u;
        g.text(nm, cx, y + h - 9 * u, ns, true, 1, CREAM);
    }
    private void come(Gfx g, int n, float far) { float a = late(n); g.push((1 - a) * far, 0, 0, 1, 0, 0, a); }
    /** The clock, plain. Gives the right edge */
    private float clock(Gfx g, float x, float y, float z, int right) {
        String t = (now.hour + 11) % 12 + 1 + ":" + String.format(Locale.ROOT, "%02d", now.minute); float tw = g.width(t, z, true); if (right != 0) x -= tw;
        g.text(t, x, y, z, true, 0, CREAM); return x + tw;
    }
    /** An icon that sways a little */
    private void sway(Gfx g, Pic p, float x, float y, float i, double speed, float deg) { g.push(0, (float) Math.sin(ms / speed * 1.3) * 1.2f * u, (float) Math.sin(ms / speed) * deg, 1, x + i / 2, y + i / 2, 1); fit(g, p, x, y, i, i, 1); g.pop(); }
    private void date(Gfx g, float x, float y, float w, float h, float z) {
        plate(g, x, y, w, h, WINE1, WINE2); float in = 13 * u * z, i = 46 * u * z, v = u * z;
        Pic p = g.pic("icon_season0" + (Math.max(0, now.season) + 1) + "_00"); if (p != null) sway(g, p, x + in, y + in, i, 900, 5);
        g.text(SEASON[Math.max(0, now.season)] + " " + now.day, x + in + i + 10 * v, y + in + 22 * v, 24 * v, true, 0, CREAM);
        g.text((now.week >= 0 && now.week < 6 ? WEEK[now.week] + ", " : "") + "Year " + now.year, x + in + i + 10 * v, y + in + 42 * v, 14.5f * v, false, 0, 0xfff0c9c4);
        float l = y + in + i + 10 * v; g.box(x + in, l, w - 2 * in, 1.4f * v, 0, 0x70ffffff, 0x70ffffff);
        p = weather(); if (p != null) sway(g, p, x + w - in - i, l + 9 * v, i, 1300, 7);
        float b = l + 47 * v; float q = clock(g, x + in, b, 44 * v, 0); g.text(half(), q + 6 * v, b, 18 * v, true, 0, 0xfff0c9c4);
    }
    private void health(Gfx g, float x, float y, float w, float h, float z) {
        plate(g, x, y, w, h, 0xff2f5f7c, 0xff173a54); float v = u * z, in = 12 * v, f = 38 * v;
        int me = 0; for (Dot d : s.people) if (d.face == 1) me = 1;
        float cx = x + in + f / 2, cy = y + in + f / 2 - 1 * v; g.dot(cx, cy, f / 2 + 1.5f * v, SILVER); g.dot(cx, cy, f / 2, 0xfffff3cf); Pic p = g.pic("map_face01_0" + me); if (p != null) fit(g, p, cx - f * 0.45f, cy - f * 0.45f, f * 0.9f, f * 0.9f, 1);
        g.text(now.level > 0 ? "Level " + now.level : "Condition", x + in + f + 10 * v, cy + 7 * v, 20 * v, true, 0, CREAM);
        boolean low = hp < 0.25f; float beat = low ? 0.5f + 0.5f * (float) Math.sin(ms / 160.0) : 0; if (low) slides = true;
        gauge(g, "HP", x + in, y + h - in - 46 * v, w - 2 * in, hp, low ? mix(0xffff8a6a, 0xffffe0a0, beat) : 0xff8df57a, low ? mix(0xffd02818, 0xfff06030, beat) : 0xff2a9c3c, v);
        gauge(g, "RP", x + in, y + h - in - 18 * v, w - 2 * in, rp, 0xff9ee2ff, 0xff2b74dc, v);
    }
    private void gauge(Gfx g, String name, float x, float y, float w, float part, int c1, int c2, float v) {
        float bh = 17 * v, bx = x + 32 * v, bw = w - 32 * v; part = Math.max(0, Math.min(1, part)); g.text(name, x, y + 14.5f * v, 18 * v, true, 0, CREAM);
        g.box(bx, y, bw, bh, bh / 2, 0xd0081824, 0xb0102838); if (part > 0.001f) { float fw = Math.max(bh - 5 * v, (bw - 5 * v) * part); g.box(bx + 2.5f * v, y + 2.5f * v, fw, bh - 5 * v, bh / 2 - 2.5f * v, c1, c2); g.box(bx + 5 * v, y + 4 * v, Math.max(0, fw - 5 * v), 2.6f * v, 1.3f * v, 0x70ffffff, 0x70ffffff); g.clip(bx + 3 * v, y + 2.5f * v, Math.max(0, fw - 1 * v), bh - 5 * v); g.glow(bx - 20 * v + (bw + 40 * v) * frac(ms % 3600000 / 2600f + (c2 & 255) / 255f), y + bh / 2, 22 * v, bh, 0x90ffffff); g.unclip(); }
        g.frame(bx, y, bw, bh, bh / 2, 1.5f * v, SILVER);
    }
    private void purse(Gfx g, float x, float y, float w, float h) {
        plate(g, x, y, w, h, 0xff4d5a58, 0xff2a3433); float c = y + h / 2 - (float) Math.sin(coin * Math.PI) * 9 * u, turn = coin > 0 ? (float) Math.abs(Math.cos((1 - coin) * Math.PI * 4)) : 1, cx = x + 25 * u; turn = Math.max(0.12f, turn);
        if (coin > 0) g.glow(cx, c, 34 * u, 34 * u, alpha(0xffffe680, coin)); g.leaf(cx, c, 26 * u * turn, 26 * u, 0, 0xff9a6a14); g.leaf(cx, c, 22.4f * u * turn, 22.4f * u, 0, 0xffffd85c); if (turn > 0.5f) g.text("G", cx, c + 5.8f * u, 16 * u, true, 1, 0xff7a4c08); c = y + h / 2;
        g.text(now.money < 0 ? "-" : String.format(Locale.ROOT, "%,d", Math.round(money)), x + w - 14 * u, c + 8.5f * u, 24 * u, true, 2, CREAM);
    }
}
