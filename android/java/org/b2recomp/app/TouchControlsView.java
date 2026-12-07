package org.b2recomp.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/**
 * On-screen touch controls (landscape) with customizable layout (edit position & resize, saved to SharedPreferences).
 * The whole state goes to native code as one SDL virtual gamepad (runtime/nnpad_sdl.c, nativeSetPad).
 * Face buttons follow Switch layout: A right, B bottom, Y left, X top.
 * Tapping the EDIT / SAVE button toggles layout editing mode; tapping SAVE persists the new layout.
 */
public class TouchControlsView extends View {
    /* SDL_GamepadButton bits */
    static final int B_SOUTH = 0, B_EAST = 1, B_WEST = 2, B_NORTH = 3, B_BACK = 4, B_START = 6,
            B_LSTICK = 7, B_RSTICK = 8, B_LSHOULDER = 9, B_RSHOULDER = 10,
            B_DUP = 11, B_DDOWN = 12, B_DLEFT = 13, B_DRIGHT = 14;
    static final int T_ZL = 100, T_ZR = 101;

    static native void nativeSetPad(int buttons, float lx, float ly, float rx, float ry, float lt, float rt);
    static native void nativeSetTouchScreen(int active, int x, int y);

    private static class Btn {
        final String label; final int id; final boolean round;
        float cx, cy, r, w, h;               /* round: centre + radius; else centre + half sizes */
        int pointer = -1;
        Btn(String label, int id, boolean round) { this.label = label; this.id = id; this.round = round; }
        boolean hit(float x, float y, float slop) {
            if (round) { float dx = x - cx, dy = y - cy; return dx * dx + dy * dy <= (r + slop) * (r + slop); }
            return Math.abs(x - cx) <= w + slop && Math.abs(y - cy) <= h + slop;
        }
    }

    private static class Stick {
        float cx, cy, r;                     /* base */
        float ox, oy;                        /* current centre (floating: moves to where the finger landed) */
        float vx, vy;                        /* -1..1 */
        int pointer = -1;
        float zoneL, zoneT, zoneR, zoneB;    /* where a touch grabs this stick */
    }

    private static class ToolBtn {
        final String label;
        float cx, cy, w, h;
        ToolBtn(String label) { this.label = label; }
        void set(float cx, float cy, float w, float h) { this.cx = cx; this.cy = cy; this.w = w; this.h = h; }
        boolean hit(float x, float y, float slop) {
            return Math.abs(x - cx) <= w + slop && Math.abs(y - cy) <= h + slop;
        }
    }

    private class Widget {
        final String id;
        final String name;
        float nx, ny;          /* normalized 0..1 relative to screen W and H */
        float cx, cy;          /* pixel position */
        float scale = 1.0f;
        final RectF bounds = new RectF();

        Widget(String id, String name, float defCx, float defCy, int W, int H) {
            this.id = id;
            this.name = name;
            this.cx = defCx;
            this.cy = defCy;
            this.nx = defCx / (float) Math.max(1, W);
            this.ny = defCy / (float) Math.max(1, H);
        }

        void updateBounds(float u) {
            float s = scale;
            switch (id) {
                case "stick_l": {
                    float r = 15f * u * s;
                    bounds.set(cx - r, cy - r, cx + r, cy + r);
                    break;
                }
                case "stick_r": {
                    float r = 12f * u * s;
                    bounds.set(cx - r, cy - r, cx + r, cy + r);
                    break;
                }
                case "dpad": {
                    float sz = 12f * u * s;
                    bounds.set(cx - sz, cy - sz, cx + sz, cy + sz);
                    break;
                }
                case "face": {
                    float sz = 20f * u * s;
                    bounds.set(cx - sz, cy - sz, cx + sz, cy + sz);
                    break;
                }
                case "zl": case "l": case "zr": case "r": {
                    float sw = 9f * u * s, sh = 4.5f * u * s;
                    bounds.set(cx - sw, cy - sh, cx + sw, cy + sh);
                    break;
                }
                case "minus": case "plus": {
                    float r = 4.5f * u * s;
                    bounds.set(cx - r, cy - r, cx + r, cy + r);
                    break;
                }
                case "l3": case "r3": {
                    float r = 4f * u * s;
                    bounds.set(cx - r, cy - r, cx + r, cy + r);
                    break;
                }
            }
        }

        boolean hit(float x, float y, float slop) {
            return x >= bounds.left - slop && x <= bounds.right + slop &&
                   y >= bounds.top - slop && y <= bounds.bottom + slop;
        }

        void applyLayout(int W, int H, float u) {
            float s = scale;
            updateBounds(u);
            switch (id) {
                case "stick_l":
                    left.cx = cx; left.cy = cy; left.r = 15f * u * s;
                    left.ox = cx; left.oy = cy;
                    left.zoneL = Math.max(0, cx - left.r * 2.2f);
                    left.zoneR = Math.min(W * 0.5f, cx + left.r * 2.2f);
                    left.zoneT = Math.max(0, cy - left.r * 2.2f);
                    left.zoneB = Math.min(H, cy + left.r * 2.2f);
                    break;
                case "stick_r":
                    right.cx = cx; right.cy = cy; right.r = 12f * u * s;
                    right.ox = cx; right.oy = cy;
                    right.zoneL = Math.max(W * 0.5f, cx - right.r * 2.2f);
                    right.zoneR = Math.min(W, cx + right.r * 2.2f);
                    right.zoneT = Math.max(0, cy - right.r * 2.2f);
                    right.zoneB = Math.min(H, cy + right.r * 2.2f);
                    break;
                case "dpad": {
                    float dc = 6f * u * s, dw = 4.2f * u * s, dl = 5f * u * s;
                    placeRect(B_DUP, cx, cy - dc, dw, dl * 0.8f);
                    placeRect(B_DDOWN, cx, cy + dc, dw, dl * 0.8f);
                    placeRect(B_DLEFT, cx - dc, cy, dl * 0.8f, dw);
                    placeRect(B_DRIGHT, cx + dc, cy, dl * 0.8f, dw);
                    break;
                }
                case "face": {
                    float fr = 7.0f * u * s, fs = 12.5f * u * s;
                    place(B_EAST, cx + fs, cy, fr);
                    place(B_SOUTH, cx, cy + fs, fr);
                    place(B_WEST, cx - fs, cy, fr);
                    place(B_NORTH, cx, cy - fs, fr);
                    break;
                }
                case "zl":
                    placeRect(T_ZL, cx, cy, 9f * u * s, 4.5f * u * s);
                    break;
                case "l":
                    placeRect(B_LSHOULDER, cx, cy, 9f * u * s, 4.5f * u * s);
                    break;
                case "zr":
                    placeRect(T_ZR, cx, cy, 9f * u * s, 4.5f * u * s);
                    break;
                case "r":
                    placeRect(B_RSHOULDER, cx, cy, 9f * u * s, 4.5f * u * s);
                    break;
                case "minus":
                    place(B_BACK, cx, cy, 4.5f * u * s);
                    break;
                case "plus":
                    place(B_START, cx, cy, 4.5f * u * s);
                    break;
                case "l3":
                    place(B_LSTICK, cx, cy, 4f * u * s);
                    break;
                case "r3":
                    place(B_RSTICK, cx, cy, 4f * u * s);
                    break;
            }
        }
    }

    private final Btn[] btns = {
        new Btn("A", B_EAST, true), new Btn("B", B_SOUTH, true), new Btn("Y", B_WEST, true), new Btn("X", B_NORTH, true),
        new Btn("L", B_LSHOULDER, false), new Btn("ZL", T_ZL, false), new Btn("R", B_RSHOULDER, false), new Btn("ZR", T_ZR, false),
        new Btn("-", B_BACK, true), new Btn("+", B_START, true),
        new Btn("L3", B_LSTICK, true), new Btn("R3", B_RSTICK, true),
        new Btn("▲", B_DUP, false), new Btn("▼", B_DDOWN, false), new Btn("◀", B_DLEFT, false), new Btn("▶", B_DRIGHT, false),
    };

    private final Stick left = new Stick(), right = new Stick();
    private final List<Widget> widgets = new ArrayList<>();
    private Widget selectedWidget = null;

    private final ToolBtn btnEditToggle = new ToolBtn("EDIT");
    private final ToolBtn btnSave = new ToolBtn("✓ SAVE");
    private final ToolBtn btnReset = new ToolBtn("RESET");
    private final ToolBtn btnMinus = new ToolBtn("−");
    private final ToolBtn btnPlus = new ToolBtn("+");
    private final ToolBtn btnHide = new ToolBtn("HIDE");

    private boolean shown = true;
    private boolean menuEnabled = true;
    private boolean stretchAspect = false;
    private int touchScreenPointerId = -1;
    private boolean editMode = false;
    private int lastMask = -1;
    private float lastLx, lastLy, lastRx, lastRy, lastLt, lastRt;

    private int dragPointerId = -1;
    private float dragOffsetX, dragOffsetY;
    private float initialPinchDist = 0f;
    private float initialPinchScale = 1.0f;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), fillOn = new Paint(Paint.ANTI_ALIAS_FLAG),
            stroke = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint editHighlight = new Paint(Paint.ANTI_ALIAS_FLAG), editDashed = new Paint(Paint.ANTI_ALIAS_FLAG),
            barFill = new Paint(Paint.ANTI_ALIAS_FLAG), saveFill = new Paint(Paint.ANTI_ALIAS_FLAG),
            saveStroke = new Paint(Paint.ANTI_ALIAS_FLAG), toolText = new Paint(Paint.ANTI_ALIAS_FLAG),
            smallText = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float dp;

    public TouchControlsView(Context ctx) {
        super(ctx);
        dp = ctx.getResources().getDisplayMetrics().density;

        fill.setColor(0x40FFFFFF); fill.setStyle(Paint.Style.FILL);
        fillOn.setColor(0x90FFFFFF); fillOn.setStyle(Paint.Style.FILL);
        stroke.setColor(0x90FFFFFF); stroke.setStyle(Paint.Style.STROKE); stroke.setStrokeWidth(2 * dp);
        text.setColor(0xD0FFFFFF); text.setTextAlign(Paint.Align.CENTER); text.setTypeface(Typeface.DEFAULT_BOLD);

        editHighlight.setColor(0xFF00E5FF); editHighlight.setStyle(Paint.Style.STROKE); editHighlight.setStrokeWidth(2.5f * dp);
        editDashed.setColor(0x60FFFFFF); editDashed.setStyle(Paint.Style.STROKE); editDashed.setStrokeWidth(1.5f * dp);
        editDashed.setPathEffect(new DashPathEffect(new float[] {6 * dp, 6 * dp}, 0));

        barFill.setColor(0xD0111111); barFill.setStyle(Paint.Style.FILL);
        saveFill.setColor(0xE02E7D32); saveFill.setStyle(Paint.Style.FILL);
        saveStroke.setColor(0xFF81C784); saveStroke.setStyle(Paint.Style.STROKE); saveStroke.setStrokeWidth(2 * dp);

        toolText.setColor(0xFFFFFFFF); toolText.setTextAlign(Paint.Align.CENTER); toolText.setTypeface(Typeface.DEFAULT_BOLD);
        smallText.setColor(0xFFEEEEEE); smallText.setTextAlign(Paint.Align.CENTER); smallText.setTypeface(Typeface.DEFAULT_BOLD);

        setFocusable(false);
    }

    private Btn find(int id) { for (Btn b : btns) if (b.id == id) return b; return null; }
    private void place(int id, float cx, float cy, float r) { Btn b = find(id); if (b != null) { b.cx = cx; b.cy = cy; b.r = r; } }
    private void placeRect(int id, float cx, float cy, float w, float h) { Btn b = find(id); if (b != null) { b.cx = cx; b.cy = cy; b.w = w; b.h = h; } }

    private static final int LAYOUT_VERSION = 2;

    private void initDefaultWidgets(int W, int H) {
        float u = Math.min(W, H) / 100f;
        widgets.clear();
        widgets.add(new Widget("stick_l", "L-STICK", 22f * u, H - 24f * u, W, H));
        widgets.add(new Widget("stick_r", "R-STICK", W - 55f * u, H - 16f * u, W, H));
        widgets.add(new Widget("dpad", "D-PAD", 48f * u, H - 16f * u, W, H));
        widgets.add(new Widget("face", "ABXY", W - 20f * u, H - 30f * u, W, H));
        widgets.add(new Widget("zl", "ZL", 12f * u, 7f * u, W, H));
        widgets.add(new Widget("l", "L", 12f * u, 18f * u, W, H));
        widgets.add(new Widget("zr", "ZR", W - 12f * u, 7f * u, W, H));
        widgets.add(new Widget("r", "R", W - 12f * u, 18f * u, W, H));
        widgets.add(new Widget("minus", "-", W / 2f - 9f * u, H - 6.5f * u, W, H));
        widgets.add(new Widget("plus", "+", W / 2f + 9f * u, H - 6.5f * u, W, H));
        widgets.add(new Widget("l3", "L3", 22f * u + 15f * u + 6f * u, (H - 24f * u) - 15f * u - 2f * u, W, H));
        widgets.add(new Widget("r3", "R3", (W - 55f * u) - 12f * u - 5f * u, (H - 16f * u) - 12f * u - 4f * u, W, H));
    }

    private void saveLayout() {
        SharedPreferences sp = getContext().getSharedPreferences("touch_controls", Context.MODE_PRIVATE);
        SharedPreferences.Editor ed = sp.edit();
        for (Widget w : widgets) {
            ed.putFloat(w.id + "_nx", w.nx);
            ed.putFloat(w.id + "_ny", w.ny);
            ed.putFloat(w.id + "_scale", w.scale);
        }
        ed.putBoolean("has_saved", true);
        ed.putInt("layout_version", LAYOUT_VERSION);
        ed.apply();
    }

    private void loadLayout(int W, int H, float u) {
        SharedPreferences sp = getContext().getSharedPreferences("touch_controls", Context.MODE_PRIVATE);
        if (!sp.getBoolean("has_saved", false)) return;
        int version = sp.getInt("layout_version", 1);
        if (version < 2) {
            // Version 2 moves - and + to the bottom
            sp.edit().remove("minus_nx").remove("minus_ny").remove("minus_scale")
                    .remove("plus_nx").remove("plus_ny").remove("plus_scale")
                    .putInt("layout_version", 2)
                    .apply();
        }
        for (Widget w : widgets) {
            if (!sp.contains(w.id + "_nx")) continue;
            float nx = sp.getFloat(w.id + "_nx", w.nx);
            float ny = sp.getFloat(w.id + "_ny", w.ny);
            float scale = sp.getFloat(w.id + "_scale", w.scale);
            w.nx = nx;
            w.ny = ny;
            w.scale = scale;
            w.cx = nx * W;
            w.cy = ny * H;
        }
    }

    private void resetLayout(int W, int H, float u) {
        SharedPreferences sp = getContext().getSharedPreferences("touch_controls", Context.MODE_PRIVATE);
        sp.edit().clear().apply();
        initDefaultWidgets(W, H);
        for (Widget w : widgets) {
            w.applyLayout(W, H, u);
        }
        selectedWidget = null;
    }

    @Override
    protected void onSizeChanged(int W, int H, int ow, int oh) {
        float u = Math.min(W, H) / 100f;
        initDefaultWidgets(W, H);
        loadLayout(W, H, u);
        for (Widget w : widgets) {
            w.applyLayout(W, H, u);
        }

        float cy = 6.5f * u;
        btnEditToggle.set(W / 2f, cy, 6.5f * u, 3.2f * u);
        btnSave.set(W / 2f, cy, 10f * u, 3.8f * u);
        btnReset.set(W / 2f - 24f * u, cy, 7.5f * u, 3.5f * u);
        btnMinus.set(W / 2f + 16f * u, cy, 4.2f * u, 3.5f * u);
        btnPlus.set(W / 2f + 25f * u, cy, 4.2f * u, 3.5f * u);
        btnHide.set(W / 2f + 36f * u, cy, 6.5f * u, 3.5f * u);
    }

    @Override
    protected void onDraw(Canvas c) {
        if (!shown) {
            if (menuEnabled) {
                drawToggle(c);
            }
            return;
        }

        if (editMode) {
            c.drawColor(0x33000000);
        }

        /* Sticks */
        for (Stick s : new Stick[] {left, right}) {
            c.drawCircle(s.ox, s.oy, s.r, fill);
            c.drawCircle(s.ox, s.oy, s.r, stroke);
            float kx = s.ox + s.vx * s.r * 0.6f, ky = s.oy + s.vy * s.r * 0.6f;
            c.drawCircle(kx, ky, s.r * 0.45f, s.pointer >= 0 ? fillOn : fill);
        }

        /* Buttons */
        RectF rf = new RectF();
        for (Btn b : btns) {
            Paint p = b.pointer >= 0 ? fillOn : fill;
            if (b.round) {
                c.drawCircle(b.cx, b.cy, b.r, p);
                c.drawCircle(b.cx, b.cy, b.r, stroke);
                text.setTextSize(Math.max(12f * dp, b.r * 0.9f));
            } else {
                rf.set(b.cx - b.w, b.cy - b.h, b.cx + b.w, b.cy + b.h);
                float rr = Math.min(b.w, b.h) * 0.4f;
                c.drawRoundRect(rf, rr, rr, p);
                c.drawRoundRect(rf, rr, rr, stroke);
                text.setTextSize(Math.max(12f * dp, Math.min(b.w, b.h) * 0.85f));
            }
            if (!b.label.isEmpty()) {
                c.drawText(b.label, b.cx, b.cy - (text.descent() + text.ascent()) / 2, text);
            }
        }

        if (editMode) {
            drawEditorOverlays(c);
            drawEditToolbar(c);
        } else {
            drawToggle(c);
        }
    }

    private void drawToggle(Canvas c) {
        RectF rf = new RectF(btnEditToggle.cx - btnEditToggle.w, btnEditToggle.cy - btnEditToggle.h,
                             btnEditToggle.cx + btnEditToggle.w, btnEditToggle.cy + btnEditToggle.h);
        float rr = Math.min(btnEditToggle.w, btnEditToggle.h) * 0.4f;
        c.drawRoundRect(rf, rr, rr, shown ? fill : fillOn);
        c.drawRoundRect(rf, rr, rr, stroke);
        toolText.setTextSize(Math.min(btnEditToggle.w, btnEditToggle.h) * 0.85f);
        String label = shown ? "EDIT" : "SHOW";
        c.drawText(label, btnEditToggle.cx, btnEditToggle.cy - (toolText.descent() + toolText.ascent()) / 2, toolText);
    }

    private void drawEditToolbar(Canvas c) {
        float u = Math.min(getWidth(), getHeight()) / 100f;
        int W = getWidth();
        float cy = 6.5f * u;

        /* Toolbar background pill */
        float barLeft = W / 2f - 33.5f * u;
        float barRight = W / 2f + 44f * u;
        RectF barRect = new RectF(barLeft, cy - 3.2f * u, barRight, cy + 3.2f * u);
        c.drawRoundRect(barRect, 6f * dp, 6f * dp, barFill);
        c.drawRoundRect(barRect, 6f * dp, 6f * dp, stroke);

        /* Draw tool buttons */
        drawToolBtn(c, btnReset, fill, stroke, "RESET");
        drawToolBtn(c, btnSave, saveFill, saveStroke, "✓ SAVE");
        drawToolBtn(c, btnMinus, fill, stroke, "−");
        drawToolBtn(c, btnPlus, fill, stroke, "+");
        drawToolBtn(c, btnHide, fill, stroke, "HIDE");
    }

    private void drawToolBtn(Canvas c, ToolBtn b, Paint bg, Paint border, String label) {
        RectF rf = new RectF(b.cx - b.w, b.cy - b.h, b.cx + b.w, b.cy + b.h);
        float rr = Math.min(b.w, b.h) * 0.4f;
        c.drawRoundRect(rf, rr, rr, bg);
        c.drawRoundRect(rf, rr, rr, border);
        toolText.setTextSize(Math.min(b.w, b.h) * 0.85f);
        c.drawText(label, b.cx, b.cy - (toolText.descent() + toolText.ascent()) / 2, toolText);
    }

    private void drawEditorOverlays(Canvas c) {
        float u = Math.min(getWidth(), getHeight()) / 100f;
        RectF rf = new RectF();
        for (Widget w : widgets) {
            boolean sel = (w == selectedWidget);
            Paint bp = sel ? editHighlight : editDashed;
            rf.set(w.bounds);
            float rr = 6f * dp;
            c.drawRoundRect(rf, rr, rr, bp);

            if (sel) {
                float ch = 4f * dp;
                c.drawCircle(rf.left, rf.top, ch, editHighlight);
                c.drawCircle(rf.right, rf.top, ch, editHighlight);
                c.drawCircle(rf.left, rf.bottom, ch, editHighlight);
                c.drawCircle(rf.right, rf.bottom, ch, editHighlight);

                String info = w.name + " (" + Math.round(w.scale * 100) + "%)";
                smallText.setTextSize(3.2f * u);
                float tw = smallText.measureText(info);
                float th = smallText.descent() - smallText.ascent();
                float lcx = w.cx;
                float lcy = Math.max(rf.top - th - 4 * dp, th + 8 * dp);
                RectF lrf = new RectF(lcx - tw / 2f - 6 * dp, lcy - th / 2f - 2 * dp,
                                      lcx + tw / 2f + 6 * dp, lcy + th / 2f + 2 * dp);
                c.drawRoundRect(lrf, 4 * dp, 4 * dp, barFill);
                c.drawText(info, lcx, lcy - (smallText.descent() + smallText.ascent()) / 2, smallText);
            }
        }

        smallText.setTextSize(3.0f * u);
        String hint = "Drag to move • Pinch or [-] [+] to resize • Tap SAVE when done";
        float hw = smallText.measureText(hint);
        float hx = getWidth() / 2f, hy = 12.5f * u;
        RectF hrf = new RectF(hx - hw / 2f - 8 * dp, hy - 7 * dp, hx + hw / 2f + 8 * dp, hy + 7 * dp);
        c.drawRoundRect(hrf, 4 * dp, 4 * dp, barFill);
        c.drawText(hint, hx, hy - (smallText.descent() + smallText.ascent()) / 2, smallText);
    }

    private boolean inZone(Stick s, float x, float y) { return x >= s.zoneL && x <= s.zoneR && y >= s.zoneT && y <= s.zoneB; }

    private void down(int pid, float x, float y) {
        for (Btn b : btns) if (b.pointer < 0 && b.hit(x, y, 8 * dp)) { b.pointer = pid; return; }
        Stick[] ss = {left, right};
        for (Stick s : ss) {
            if (s.pointer >= 0) continue;
            float dx = x - s.cx, dy = y - s.cy;
            if (dx * dx + dy * dy <= (s.r * 1.6f) * (s.r * 1.6f) || inZone(s, x, y)) {
                s.pointer = pid; s.ox = x; s.oy = y; s.vx = 0; s.vy = 0;
                return;
            }
        }
    }

    private void move(int pid, float x, float y) {
        for (Stick s : new Stick[] {left, right}) {
            if (s.pointer != pid) continue;
            float dx = (x - s.ox) / s.r, dy = (y - s.oy) / s.r, len = (float) Math.sqrt(dx * dx + dy * dy);
            if (len > 1f) { dx /= len; dy /= len; }
            s.vx = dx; s.vy = dy;
            return;
        }
        for (Btn b : btns) {
            if (b.pointer != pid) continue;
            if (b.hit(x, y, 12 * dp)) return;
            b.pointer = -1;
            for (Btn o : btns) if (o.pointer < 0 && o.hit(x, y, 4 * dp) && sameGroup(b, o)) { o.pointer = pid; break; }
            return;
        }
    }

    private static boolean isDpad(int id) { return id >= B_DUP && id <= B_DRIGHT; }
    private static boolean isFace(int id) { return id <= B_NORTH; }
    private static boolean sameGroup(Btn a, Btn b) { return (isDpad(a.id) && isDpad(b.id)) || (isFace(a.id) && isFace(b.id)); }

    private void up(int pid) {
        for (Btn b : btns) if (b.pointer == pid) b.pointer = -1;
        for (Stick s : new Stick[] {left, right}) if (s.pointer == pid) { s.pointer = -1; s.vx = 0; s.vy = 0; s.ox = s.cx; s.oy = s.cy; }
    }

    private void releaseAll() {
        for (Btn b : btns) b.pointer = -1;
        for (Stick s : new Stick[] {left, right}) { s.pointer = -1; s.vx = 0; s.vy = 0; s.ox = s.cx; s.oy = s.cy; }
    }

    private float distance(float x1, float y1, float x2, float y2) {
        float dx = x1 - x2, dy = y1 - y2;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }

    private void handleEditTouch(MotionEvent e, int action, int actionIndex) {
        float u = Math.min(getWidth(), getHeight()) / 100f;
        int W = getWidth(), H = getHeight();

        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                float x = e.getX(actionIndex), y = e.getY(actionIndex);
                int pid = e.getPointerId(actionIndex);

                if (btnSave.hit(x, y, 6 * dp) || btnEditToggle.hit(x, y, 6 * dp)) {
                    saveLayout();
                    editMode = false;
                    selectedWidget = null;
                    dragPointerId = -1;
                    releaseAll();
                    send();
                    invalidate();
                    return;
                }
                if (btnReset.hit(x, y, 6 * dp)) {
                    resetLayout(W, H, u);
                    invalidate();
                    return;
                }
                if (btnMinus.hit(x, y, 6 * dp)) {
                    if (selectedWidget != null) {
                        selectedWidget.scale = Math.max(0.5f, selectedWidget.scale - 0.1f);
                        selectedWidget.applyLayout(W, H, u);
                    } else {
                        for (Widget w : widgets) {
                            w.scale = Math.max(0.5f, w.scale - 0.1f);
                            w.applyLayout(W, H, u);
                        }
                    }
                    invalidate();
                    return;
                }
                if (btnPlus.hit(x, y, 6 * dp)) {
                    if (selectedWidget != null) {
                        selectedWidget.scale = Math.min(2.5f, selectedWidget.scale + 0.1f);
                        selectedWidget.applyLayout(W, H, u);
                    } else {
                        for (Widget w : widgets) {
                            w.scale = Math.min(2.5f, w.scale + 0.1f);
                            w.applyLayout(W, H, u);
                        }
                    }
                    invalidate();
                    return;
                }
                if (btnHide.hit(x, y, 6 * dp)) {
                    shown = false;
                    editMode = false;
                    selectedWidget = null;
                    dragPointerId = -1;
                    saveLayout();
                    releaseAll();
                    send();
                    invalidate();
                    return;
                }

                if (e.getPointerCount() == 2) {
                    initialPinchDist = distance(e.getX(0), e.getY(0), e.getX(1), e.getY(1));
                    initialPinchScale = selectedWidget != null ? selectedWidget.scale : 1.0f;
                    dragPointerId = -1;
                    return;
                }

                Widget touched = null;
                for (int k = widgets.size() - 1; k >= 0; k--) {
                    Widget w = widgets.get(k);
                    if (w.hit(x, y, 10 * dp)) {
                        touched = w;
                        break;
                    }
                }
                if (touched != null) {
                    selectedWidget = touched;
                    dragPointerId = pid;
                    dragOffsetX = x - touched.cx;
                    dragOffsetY = y - touched.cy;
                } else {
                    selectedWidget = null;
                    dragPointerId = -1;
                }
                invalidate();
                break;
            }

            case MotionEvent.ACTION_MOVE: {
                if (e.getPointerCount() >= 2 && initialPinchDist > 20f) {
                    float curDist = distance(e.getX(0), e.getY(0), e.getX(1), e.getY(1));
                    float factor = curDist / initialPinchDist;
                    float newScale = Math.max(0.5f, Math.min(2.5f, initialPinchScale * factor));
                    if (selectedWidget != null) {
                        selectedWidget.scale = newScale;
                        selectedWidget.applyLayout(W, H, u);
                    }
                    invalidate();
                } else if (dragPointerId >= 0 && selectedWidget != null) {
                    int idx = e.findPointerIndex(dragPointerId);
                    if (idx >= 0) {
                        float x = e.getX(idx), y = e.getY(idx);
                        float ncx = x - dragOffsetX;
                        float ncy = y - dragOffsetY;
                        float margin = 6f * u;
                        ncx = Math.max(margin, Math.min(W - margin, ncx));
                        ncy = Math.max(margin, Math.min(H - margin, ncy));
                        selectedWidget.cx = ncx;
                        selectedWidget.cy = ncy;
                        selectedWidget.nx = ncx / (float) Math.max(1, W);
                        selectedWidget.ny = ncy / (float) Math.max(1, H);
                        selectedWidget.applyLayout(W, H, u);
                        invalidate();
                    }
                }
                break;
            }

            case MotionEvent.ACTION_POINTER_UP: {
                int pid = e.getPointerId(actionIndex);
                if (pid == dragPointerId) dragPointerId = -1;
                initialPinchDist = 0f;
                break;
            }

            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL: {
                dragPointerId = -1;
                initialPinchDist = 0f;
                break;
            }
        }
    }

    private void sendTouchScreen(int active, float sx, float sy) {
        if (active == 0) {
            try {
                nativeSetTouchScreen(0, 0, 0);
            } catch (UnsatisfiedLinkError ignored) {}
            return;
        }
        int W = Math.max(1, getWidth()), H = Math.max(1, getHeight());
        float x0 = 0f, y0 = 0f, vw = W, vh = H;
        if (!stretchAspect) {
            if (W * 720 > H * 1280) {
                vw = H * 1280f / 720f;
                vh = H;
                x0 = (W - vw) * 0.5f;
            } else {
                vw = W;
                vh = W * 720f / 1280f;
                y0 = (H - vh) * 0.5f;
            }
        }
        int tx = Math.round(((sx - x0) / Math.max(1f, vw)) * 1280f);
        int ty = Math.round(((sy - y0) / Math.max(1f, vh)) * 720f);
        if (tx < 0) tx = 0; else if (tx > 1279) tx = 1279;
        if (ty < 0) ty = 0; else if (ty > 719) ty = 719;
        try {
            nativeSetTouchScreen(1, tx, ty);
        } catch (UnsatisfiedLinkError ignored) {}
    }

    private void handleGameTouchScreen(MotionEvent e, int a, int i) {
        switch (a) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (touchScreenPointerId < 0) {
                    touchScreenPointerId = e.getPointerId(i);
                    sendTouchScreen(1, e.getX(i), e.getY(i));
                }
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                if (touchScreenPointerId >= 0) {
                    int idx = e.findPointerIndex(touchScreenPointerId);
                    if (idx >= 0) {
                        sendTouchScreen(1, e.getX(idx), e.getY(idx));
                    }
                }
                break;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int pid = e.getPointerId(i);
                if (pid == touchScreenPointerId) {
                    touchScreenPointerId = -1;
                    sendTouchScreen(0, 0f, 0f);
                }
                break;
            }
            case MotionEvent.ACTION_CANCEL: {
                touchScreenPointerId = -1;
                sendTouchScreen(0, 0f, 0f);
                break;
            }
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked(), i = e.getActionIndex();
        if (editMode) {
            handleEditTouch(e, a, i);
            return true;
        }

        if (!shown) {
            if ((a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_POINTER_DOWN) && menuEnabled) {
                float x = e.getX(i), y = e.getY(i);
                if (btnEditToggle.hit(x, y, 6 * dp)) {
                    touchScreenPointerId = -1;
                    sendTouchScreen(0, 0f, 0f);
                    shown = true;
                    invalidate();
                    return true;
                }
            }
            handleGameTouchScreen(e, a, i);
            return true;
        }

        switch (a) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN:
                float x = e.getX(i), y = e.getY(i);
                if (menuEnabled && btnEditToggle.hit(x, y, 6 * dp)) {
                    editMode = true;
                    selectedWidget = null;
                    releaseAll();
                    send();
                    invalidate();
                    return true;
                }
                down(e.getPointerId(i), x, y);
                break;
            case MotionEvent.ACTION_MOVE:
                for (int k = 0; k < e.getPointerCount(); k++) move(e.getPointerId(k), e.getX(k), e.getY(k));
                break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP:
                up(e.getPointerId(i));
                break;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                break;
        }
        send();
        invalidate();
        return true;
    }

    private void send() {
        if (editMode) {
            try {
                nativeSetPad(0, 0, 0, 0, 0, 0, 0);
            } catch (UnsatisfiedLinkError err) {}
            return;
        }
        int mask = 0;
        float lt = 0, rt = 0;
        for (Btn b : btns) {
            if (b.pointer < 0) continue;
            if (b.id == T_ZL) lt = 1; else if (b.id == T_ZR) rt = 1; else mask |= 1 << b.id;
        }
        if (mask == lastMask && left.vx == lastLx && left.vy == lastLy && right.vx == lastRx && right.vy == lastRy && lt == lastLt && rt == lastRt) return;
        lastMask = mask; lastLx = left.vx; lastLy = left.vy; lastRx = right.vx; lastRy = right.vy; lastLt = lt; lastRt = rt;
        try {
            nativeSetPad(mask, left.vx, left.vy, right.vx, right.vy, lt, rt);
        } catch (UnsatisfiedLinkError err) {
            /* native library not loaded yet */
        }
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        send();
    }

    public void setMenuEnabled(boolean enabled) {
        menuEnabled = enabled;
        if (!enabled) {
            shown = false;
            editMode = false;
        }
        invalidate();
    }

    public void setStretchAspect(boolean stretch) {
        stretchAspect = stretch;
    }

    public void setShown(boolean on) {
        shown = on;
        if (!on) editMode = false;
        touchScreenPointerId = -1;
        sendTouchScreen(0, 0f, 0f);
        releaseAll();
        send();
        invalidate();
    }
}
