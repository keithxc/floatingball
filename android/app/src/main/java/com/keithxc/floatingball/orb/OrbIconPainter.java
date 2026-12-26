package com.keithxc.floatingball.orb;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;

/** Crisp vector Canvas icon painter aligned with desktop FloatingBall's FloatingIcons language. */
public final class OrbIconPainter {
    public static final String ICON_LAUNCHER = "launcher";
    public static final String ICON_CONTROL = "control";
    public static final String ICON_SCREENSHOT = "screenshot";
    public static final String ICON_LAST_APP = "last_app";
    public static final String ICON_BACK = "back";
    public static final String ICON_CLOSE = "close";
    public static final String ICON_TORCH = "torch";
    public static final String ICON_WIFI = "wifi";
    public static final String ICON_BLUETOOTH = "bluetooth";
    public static final String ICON_ROTATE = "rotate";
    public static final String ICON_NOTIFICATIONS = "notifications";
    public static final String ICON_QUICK_SETTINGS = "quick_settings";
    public static final String ICON_RECENTS = "recents";
    public static final String ICON_LOCK = "lock";
    public static final String ICON_SUN = "sun";
    public static final String ICON_VOLUME = "volume";
    public static final String ICON_VOLUME_MUTE = "volume_mute";
    public static final String ICON_MUSIC = "music";
    public static final String ICON_MEDIA_PREV = "media_prev";
    public static final String ICON_MEDIA_PLAY = "media_play";
    public static final String ICON_MEDIA_NEXT = "media_next";
    public static final String ICON_CHEVRON_RIGHT = "chevron_right";
    public static final String ICON_ORB = "orb";
    public static final String ICON_CAPSULE = "capsule";

    private OrbIconPainter() {}

    public static void draw(Canvas c, String iconId, float cx, float cy, float size, int color) {
        Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeCap(Paint.Cap.ROUND);
        stroke.setStrokeJoin(Paint.Join.ROUND);
        stroke.setStrokeWidth(Math.max(1.8f, size * 0.105f));
        stroke.setColor(color);

        Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
        fill.setStyle(Paint.Style.FILL);
        fill.setColor(color);

        float r = size * 0.42f;
        switch (iconId) {
            case ICON_LAUNCHER:
                drawGrid(c, cx, cy, r, fill);
                break;
            case ICON_CONTROL:
                drawSliders(c, cx, cy, r, stroke, fill);
                break;
            case ICON_SCREENSHOT:
                drawCaptureFrame(c, cx, cy, r, stroke, fill);
                break;
            case ICON_LAST_APP:
                drawSwapArrows(c, cx, cy, r, stroke);
                break;
            case ICON_BACK:
                drawBackChevron(c, cx, cy, r, stroke);
                break;
            case ICON_CLOSE:
                drawCloseX(c, cx, cy, r * 0.78f, stroke);
                break;
            case ICON_TORCH:
                drawTorch(c, cx, cy, r, stroke);
                break;
            case ICON_WIFI:
                drawWifi(c, cx, cy, r, stroke, fill);
                break;
            case ICON_BLUETOOTH:
                drawBluetooth(c, cx, cy, r, stroke);
                break;
            case ICON_ROTATE:
                drawRotate(c, cx, cy, r, stroke);
                break;
            case ICON_NOTIFICATIONS:
                drawBell(c, cx, cy, r, stroke, fill);
                break;
            case ICON_QUICK_SETTINGS:
                drawQuickSettings(c, cx, cy, r, stroke, fill);
                break;
            case ICON_RECENTS:
                drawRecents(c, cx, cy, r, stroke);
                break;
            case ICON_LOCK:
                drawLock(c, cx, cy, r, stroke);
                break;
            case ICON_SUN:
                drawSun(c, cx, cy, r, stroke);
                break;
            case ICON_VOLUME:
                drawVolume(c, cx, cy, r, stroke, fill, false);
                break;
            case ICON_VOLUME_MUTE:
                drawVolume(c, cx, cy, r, stroke, fill, true);
                break;
            case ICON_MUSIC:
                drawMusic(c, cx, cy, r, stroke, fill);
                break;
            case ICON_MEDIA_PREV:
                drawMediaSkip(c, cx, cy, r, fill, stroke, true);
                break;
            case ICON_MEDIA_PLAY:
                drawMediaPlay(c, cx, cy, r, fill);
                break;
            case ICON_MEDIA_NEXT:
                drawMediaSkip(c, cx, cy, r, fill, stroke, false);
                break;
            case ICON_CHEVRON_RIGHT:
                drawChevronRight(c, cx, cy, r, stroke);
                break;
            case ICON_ORB:
                drawOrb(c, cx, cy, r, stroke);
                break;
            case ICON_CAPSULE:
                drawCapsule(c, cx, cy, r, stroke);
                break;
            default:
                c.drawCircle(cx, cy, r * 0.55f, stroke);
                break;
        }
    }

    private static void drawGrid(Canvas c, float cx, float cy, float r, Paint fill) {
        float cell = r * 0.62f;
        float gap = r * 0.24f;
        float rad = cell * 0.28f;
        float[] ox = {-gap * 0.5f - cell, gap * 0.5f};
        float[] oy = {-gap * 0.5f - cell, gap * 0.5f};
        for (float x : ox) {
            for (float y : oy) {
                c.drawRoundRect(new RectF(cx + x, cy + y, cx + x + cell, cy + y + cell), rad, rad, fill);
            }
        }
    }

    private static void drawSliders(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill) {
        float y1 = cy - r * 0.45f;
        float y2 = cy + r * 0.45f;
        c.drawLine(cx - r, y1, cx + r, y1, stroke);
        c.drawLine(cx - r, y2, cx + r, y2, stroke);
        float knob = r * 0.28f;
        c.drawCircle(cx - r * 0.34f, y1, knob, fill);
        c.drawCircle(cx + r * 0.34f, y2, knob, fill);
    }

    private static void drawCaptureFrame(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill) {
        float leg = r * 0.48f;
        c.drawLine(cx - r, cy - r + leg, cx - r, cy - r, stroke);
        c.drawLine(cx - r, cy - r, cx - r + leg, cy - r, stroke);
        c.drawLine(cx + r - leg, cy - r, cx + r, cy - r, stroke);
        c.drawLine(cx + r, cy - r, cx + r, cy - r + leg, stroke);
        c.drawLine(cx - r, cy + r - leg, cx - r, cy + r, stroke);
        c.drawLine(cx - r, cy + r, cx - r + leg, cy + r, stroke);
        c.drawLine(cx + r - leg, cy + r, cx + r, cy + r, stroke);
        c.drawLine(cx + r, cy + r, cx + r, cy + r - leg, stroke);
        c.drawCircle(cx, cy, r * 0.22f, fill);
    }

    private static void drawSwapArrows(Canvas c, float cx, float cy, float r, Paint stroke) {
        float y1 = cy - r * 0.36f;
        float y2 = cy + r * 0.36f;
        float tip = r * 0.36f;
        c.drawLine(cx - r * 0.85f, y1, cx + r * 0.85f, y1, stroke);
        c.drawLine(cx + r * 0.85f - tip, y1 - tip, cx + r * 0.85f, y1, stroke);
        c.drawLine(cx + r * 0.85f - tip, y1 + tip, cx + r * 0.85f, y1, stroke);
        c.drawLine(cx + r * 0.85f, y2, cx - r * 0.85f, y2, stroke);
        c.drawLine(cx - r * 0.85f + tip, y2 - tip, cx - r * 0.85f, y2, stroke);
        c.drawLine(cx - r * 0.85f + tip, y2 + tip, cx - r * 0.85f, y2, stroke);
    }

    private static void drawBackChevron(Canvas c, float cx, float cy, float r, Paint stroke) {
        float shift = r * 0.14f;
        c.drawLine(cx + r * 0.35f - shift, cy - r * 0.72f, cx - r * 0.45f - shift, cy, stroke);
        c.drawLine(cx - r * 0.45f - shift, cy, cx + r * 0.35f - shift, cy + r * 0.72f, stroke);
    }

    private static void drawCloseX(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawLine(cx - r, cy - r, cx + r, cy + r, stroke);
        c.drawLine(cx + r, cy - r, cx - r, cy + r, stroke);
    }

    private static void drawTorch(Canvas c, float cx, float cy, float r, Paint stroke) {
        Path p = new Path();
        p.moveTo(cx - r * 0.48f, cy - r * 0.72f);
        p.lineTo(cx + r * 0.48f, cy - r * 0.72f);
        p.lineTo(cx + r * 0.24f, cy - r * 0.12f);
        p.lineTo(cx + r * 0.24f, cy + r * 0.85f);
        p.lineTo(cx - r * 0.24f, cy + r * 0.85f);
        p.lineTo(cx - r * 0.24f, cy - r * 0.12f);
        p.close();
        c.drawPath(p, stroke);
        c.drawLine(cx - r * 0.35f, cy - r * 0.96f, cx + r * 0.35f, cy - r * 0.96f, stroke);
    }

    private static void drawWifi(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill) {
        float by = cy + r * 0.62f;
        c.drawCircle(cx, by, r * 0.14f, fill);
        c.drawArc(new RectF(cx - r * 0.58f, by - r * 0.58f, cx + r * 0.58f, by + r * 0.58f), -135f, 90f, false, stroke);
        c.drawArc(new RectF(cx - r * 1.02f, by - r * 1.02f, cx + r * 1.02f, by + r * 1.02f), -135f, 90f, false, stroke);
    }

    private static void drawBluetooth(Canvas c, float cx, float cy, float r, Paint stroke) {
        Path p = new Path();
        p.moveTo(cx - r * 0.42f, cy - r * 0.40f);
        p.lineTo(cx + r * 0.46f, cy + r * 0.42f);
        p.lineTo(cx, cy + r * 0.86f);
        p.lineTo(cx, cy - r * 0.86f);
        p.lineTo(cx + r * 0.46f, cy - r * 0.42f);
        p.lineTo(cx - r * 0.42f, cy + r * 0.40f);
        c.drawPath(p, stroke);
    }

    private static void drawRotate(Canvas c, float cx, float cy, float r, Paint stroke) {
        RectF oval = new RectF(cx - r * 0.78f, cy - r * 0.78f, cx + r * 0.78f, cy + r * 0.78f);
        c.drawArc(oval, -50f, 275f, false, stroke);
        c.drawLine(cx + r * 0.48f, cy - r * 0.86f, cx + r * 0.55f, cy - r * 0.46f, stroke);
        c.drawLine(cx + r * 0.88f, cy - r * 0.54f, cx + r * 0.55f, cy - r * 0.46f, stroke);
    }

    private static void drawBell(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill) {
        Path p = new Path();
        p.moveTo(cx - r * 0.68f, cy + r * 0.42f);
        p.lineTo(cx - r * 0.52f, cy - r * 0.16f);
        p.arcTo(new RectF(cx - r * 0.52f, cy - r * 0.78f, cx + r * 0.52f, cy + r * 0.24f), 180f, 180f);
        p.lineTo(cx + r * 0.68f, cy + r * 0.42f);
        p.close();
        c.drawPath(p, stroke);
        c.drawCircle(cx, cy + r * 0.72f, r * 0.14f, fill);
    }

    private static void drawRecents(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawRoundRect(new RectF(cx - r * 0.78f, cy - r * 0.58f, cx + r * 0.30f, cy + r * 0.58f), r * 0.2f, r * 0.2f, stroke);
        c.drawLine(cx + r * 0.62f, cy - r * 0.42f, cx + r * 0.62f, cy + r * 0.42f, stroke);
    }

    private static void drawLock(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawRoundRect(new RectF(cx - r * 0.68f, cy - r * 0.08f, cx + r * 0.68f, cy + r * 0.82f), r * 0.22f, r * 0.22f, stroke);
        c.drawArc(new RectF(cx - r * 0.42f, cy - r * 0.86f, cx + r * 0.42f, cy + r * 0.12f), 180f, 180f, false, stroke);
    }

    private static void drawQuickSettings(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill) {
        RectF top = new RectF(cx - r * 0.85f, cy - r * 0.68f, cx + r * 0.85f, cy - r * 0.10f);
        RectF bot = new RectF(cx - r * 0.85f, cy + r * 0.10f, cx + r * 0.85f, cy + r * 0.68f);
        c.drawRoundRect(top, r * 0.29f, r * 0.29f, stroke);
        c.drawRoundRect(bot, r * 0.29f, r * 0.29f, stroke);
        c.drawCircle(cx + r * 0.44f, top.centerY(), r * 0.16f, fill);
        c.drawCircle(cx - r * 0.44f, bot.centerY(), r * 0.16f, fill);
    }

    private static void drawSun(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawCircle(cx, cy, r * 0.42f, stroke);
        for (int i = 0; i < 8; i++) {
            double rad = Math.toRadians(i * 45.0);
            float cos = (float) Math.cos(rad);
            float sin = (float) Math.sin(rad);
            c.drawLine(cx + cos * r * 0.68f, cy + sin * r * 0.68f,
                cx + cos * r * 0.96f, cy + sin * r * 0.96f, stroke);
        }
    }

    private static void drawVolume(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill, boolean muted) {
        Path p = new Path();
        p.moveTo(cx - r * 0.86f, cy - r * 0.28f);
        p.lineTo(cx - r * 0.44f, cy - r * 0.28f);
        p.lineTo(cx - r * 0.04f, cy - r * 0.68f);
        p.lineTo(cx - r * 0.04f, cy + r * 0.68f);
        p.lineTo(cx - r * 0.44f, cy + r * 0.28f);
        p.lineTo(cx - r * 0.86f, cy + r * 0.28f);
        p.close();
        c.drawPath(p, fill);
        if (muted) {
            c.drawLine(cx + r * 0.24f, cy - r * 0.34f, cx + r * 0.84f, cy + r * 0.34f, stroke);
            c.drawLine(cx + r * 0.84f, cy - r * 0.34f, cx + r * 0.24f, cy + r * 0.34f, stroke);
        } else {
            c.drawArc(new RectF(cx - r * 0.20f, cy - r * 0.42f, cx + r * 0.48f, cy + r * 0.42f), -48f, 96f, false, stroke);
            c.drawArc(new RectF(cx - r * 0.06f, cy - r * 0.72f, cx + r * 0.86f, cy + r * 0.72f), -48f, 96f, false, stroke);
        }
    }

    private static void drawMusic(Canvas c, float cx, float cy, float r, Paint stroke, Paint fill) {
        c.drawCircle(cx - r * 0.46f, cy + r * 0.56f, r * 0.24f, fill);
        c.drawCircle(cx + r * 0.44f, cy + r * 0.38f, r * 0.24f, fill);
        c.drawLine(cx - r * 0.26f, cy + r * 0.50f, cx - r * 0.26f, cy - r * 0.54f, stroke);
        c.drawLine(cx + r * 0.64f, cy + r * 0.32f, cx + r * 0.64f, cy - r * 0.72f, stroke);
        c.drawLine(cx - r * 0.26f, cy - r * 0.54f, cx + r * 0.64f, cy - r * 0.72f, stroke);
    }

    private static void drawMediaSkip(Canvas c, float cx, float cy, float r, Paint fill, Paint stroke, boolean prev) {
        float dir = prev ? -1f : 1f;
        Path tri = new Path();
        tri.moveTo(cx + dir * r * 0.42f, cy);
        tri.lineTo(cx - dir * r * 0.46f, cy - r * 0.56f);
        tri.lineTo(cx - dir * r * 0.46f, cy + r * 0.56f);
        tri.close();
        c.drawPath(tri, fill);
        float barX = cx + dir * r * 0.54f;
        c.drawLine(barX, cy - r * 0.52f, barX, cy + r * 0.52f, stroke);
    }

    private static void drawMediaPlay(Canvas c, float cx, float cy, float r, Paint fill) {
        Path tri = new Path();
        tri.moveTo(cx + r * 0.62f, cy);
        tri.lineTo(cx - r * 0.42f, cy - r * 0.60f);
        tri.lineTo(cx - r * 0.42f, cy + r * 0.60f);
        tri.close();
        c.drawPath(tri, fill);
    }

    private static void drawChevronRight(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawLine(cx - r * 0.26f, cy - r * 0.56f, cx + r * 0.32f, cy, stroke);
        c.drawLine(cx + r * 0.32f, cy, cx - r * 0.26f, cy + r * 0.56f, stroke);
    }

    private static void drawOrb(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawCircle(cx, cy, r * 0.82f, stroke);
        c.drawCircle(cx, cy, r * 0.40f, stroke);
    }

    private static void drawCapsule(Canvas c, float cx, float cy, float r, Paint stroke) {
        c.drawRoundRect(new RectF(cx - r * 0.38f, cy - r * 0.84f, cx + r * 0.38f, cy + r * 0.84f),
            r * 0.38f, r * 0.38f, stroke);
    }
}
