package com.keithxc.floatingball.orb;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;

/**
 * Direct Android port of desktop FloatingBall's vertical liquid-glass CapsuleSlider
 * (systempopover_widgets.cpp):
 * - Rounded obsidian glass capsule track
 * - Liquid gradient fill rising from bottom with luminous optical meniscus line
 * - Crisp top numeric readout + centered bottom vector icon
 * - Optional tap-bottom-icon callback (e.g. instant mute toggle on Volume)
 */
final class CapsuleSliderView extends View {
    interface Listener {
        void onValueChanged(int percent);
        void onBottomIconTapped();
    }

    private final float dp;
    private String iconId;
    private final int fillRgb;
    private final int activeIconColor;
    private final Listener listener;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);

    private int percent;
    private boolean muted = false;
    private boolean dragging = false;
    private float downY = 0f;
    private boolean movedDuringTouch = false;

    CapsuleSliderView(
        Context ctx,
        String iconId,
        int fillRgb,
        int activeIconColor,
        int initialPercent,
        Listener listener
    ) {
        super(ctx);
        this.dp = Math.max(1f, ctx.getResources().getDisplayMetrics().density);
        this.iconId = iconId;
        this.fillRgb = fillRgb & 0x00FFFFFF;
        this.activeIconColor = activeIconColor;
        this.percent = Math.max(0, Math.min(100, initialPercent));
        this.listener = listener;
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
    }

    void setVisualState(int nextPercent, boolean nextMuted, String nextIconId) {
        this.percent = Math.max(0, Math.min(100, nextPercent));
        this.muted = nextMuted;
        if (nextIconId != null) this.iconId = nextIconId;
        invalidate();
    }

    @Override public boolean onTouchEvent(MotionEvent ev) {
        int h = Math.max(1, getHeight());
        switch (ev.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downY = ev.getY();
                movedDuringTouch = false;
                dragging = true;
                // Only apply jump on down if not tapping the bottom icon zone
                if (ev.getY() < h - 34f * dp) {
                    applyTouchY(ev.getY(), h);
                } else {
                    invalidate();
                }
                return true;

            case MotionEvent.ACTION_MOVE:
                if (Math.abs(ev.getY() - downY) > 6f * dp) movedDuringTouch = true;
                applyTouchY(ev.getY(), h);
                return true;

            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                boolean tapBottom = !movedDuringTouch
                    && ev.getActionMasked() == MotionEvent.ACTION_UP
                    && ev.getY() >= h - 34f * dp;
                dragging = false;
                invalidate();
                if (tapBottom && listener != null) {
                    listener.onBottomIconTapped();
                }
                return true;
            default:
                return super.onTouchEvent(ev);
        }
    }

    private void applyTouchY(float y, int h) {
        float ratio = 1f - (y / h);
        int next = Math.max(0, Math.min(100, Math.round(ratio * 100f)));
        if (next != percent || muted) {
            percent = next;
            if (muted && next > 0) muted = false;
            invalidate();
            if (listener != null) listener.onValueChanged(percent);
        }
    }

    @Override protected void onDraw(Canvas c) {
        int w = getWidth();
        int h = getHeight();
        if (w <= 0 || h <= 0) return;

        float inset = 0.6f * dp;
        RectF r = new RectF(inset, inset, w - inset, h - inset);
        float radius = 15f * dp;

        Path track = new Path();
        track.addRoundRect(r, radius, radius, Path.Direction.CW);

        // Obsidian translucent track (matches PC QColor(255,255,255,10/16))
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(dragging ? 0x1EFFFFFF : 0x14FFFFFF);
        c.drawPath(track, paint);

        float frac = Math.max(0f, Math.min(1f, percent / 100f));
        float fillH = r.height() * frac;
        float fillTop = r.bottom - fillH;

        if (fillH > 0.5f) {
            c.save();
            c.clipPath(track);
            int baseR = muted ? 148 : Color.red(fillRgb);
            int baseG = muted ? 163 : Color.green(fillRgb);
            int baseB = muted ? 184 : Color.blue(fillRgb);
            int topAlpha = muted ? 72 : (dragging ? 128 : 96);
            int botAlpha = muted ? 36 : (dragging ? 72 : 48);
            paint.setShader(new LinearGradient(
                r.left, fillTop, r.left, r.bottom,
                Color.argb(topAlpha, baseR, baseG, baseB),
                Color.argb(botAlpha, baseR, baseG, baseB),
                Shader.TileMode.CLAMP
            ));
            c.drawRect(r.left, fillTop, r.right, r.bottom + 1f, paint);
            paint.setShader(null);

            // Luminous liquid-glass meniscus line at fluid level
            if (frac < 0.985f) {
                int mAlpha = muted ? 120 : (dragging ? 240 : 195);
                int mColor = muted
                    ? Color.argb(mAlpha, 203, 213, 225)
                    : Color.argb(mAlpha, Math.min(255, baseR + 42), Math.min(255, baseG + 42), Math.min(255, baseB + 42));
                paint.setStyle(Paint.Style.STROKE);
                paint.setStrokeWidth((dragging ? 1.8f : 1.4f) * dp);
                paint.setColor(mColor);
                c.drawLine(r.left + dp, fillTop + 0.7f * dp, r.right - dp, fillTop + 0.7f * dp, paint);
            }
            c.restore();
        }

        // Crisp optical rim
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth((dragging ? 1.3f : 1.0f) * dp);
        if (muted) {
            paint.setColor(0x91FB7185);
        } else if (dragging) {
            paint.setColor(0x88FFFFFF);
        } else {
            paint.setColor(0x28FFFFFF);
        }
        c.drawPath(track, paint);

        // Top numeric readout (clean ice-white)
        textPaint.setTextSize(10.5f * dp);
        String badge = muted ? "静音" : (percent + "%");
        textPaint.setColor(muted ? 0xFFFDA4AF : (dragging ? 0xFFFFFFFF : (frac <= 0.01f ? 0xAABAC4D2 : 0xE2F2F6FC)));
        c.drawText(badge, r.centerX(), 18f * dp, textPaint);

        // Bottom centered vector icon (tinted to match liquid fill)
        int iconColor = muted ? 0xFFFB7185 : (frac > 0.02f ? activeIconColor : 0xB0A8B2C2);
        OrbIconPainter.draw(c, iconId, r.centerX(), r.bottom - 18f * dp, 17f * dp, iconColor);
    }
}
