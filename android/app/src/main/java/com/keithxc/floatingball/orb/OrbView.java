package com.keithxc.floatingball.orb;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import com.keithxc.floatingball.core.FbSpecGen;
import com.keithxc.floatingball.core.LauncherConfig;
import java.text.SimpleDateFormat;
import java.util.Collections;
import java.util.Date;
import java.util.Locale;

/**
 * Floating Obsidian Status Orb ported from desktop FloatingBall (floatingball_paint.cpp +
 * statusorbrenderer.cpp):
 * - Circular 24H clock + battery/brightness/volume/network arcs
 * - Slim vertical Edge Capsule morph when pushed outward toward the bezel
 * - Unified touch state machine: Tap (toggle fan), Inward Slide (1-stroke flick),
 *   380ms Stationary Hold (reposition & snap to left/right edge).
 */
public final class OrbView extends View {
    public interface Listener {
        void onTap();
        void onFlickStart(float rawX, float rawY);
        void onFlickMove(float rawX, float rawY);
        void onFlickEnd(float rawX, float rawY, boolean canceled);
        void onDragStart(float rawX, float rawY);
        void onDragMove(float rawX, float rawY);
        void onDragEnd(float rawX, float rawY);
        void onTuckRequested(boolean tuck);
    }

    private static final int MODE_IDLE = 0;
    private static final int MODE_DRAG = 1;
    private static final int MODE_FLICK = 2;
    private static final int MODE_TUCKED_ACTION = 3;
    private static final long HOLD_TO_DRAG_MS = FbSpecGen.HOLD_TO_DRAG_MS;

    private final Listener listener;
    private final float density;
    private final float slopPx;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final SimpleDateFormat hourFmt = new SimpleDateFormat("HH", Locale.US);
    private final SimpleDateFormat minFmt = new SimpleDateFormat("mm", Locale.US);

    private OrbStatusReader.Snapshot status;
    private boolean fanOpen = false;
    private boolean leftEdge = false;
    private boolean tucked = false;
    private boolean tuckArmed = false;
    private int touchMode = MODE_IDLE;
    private float downRawX;
    private float downRawY;
    private float lastRawX;
    private float lastRawY;

    private final Runnable holdDragRunnable;

    public OrbView(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        this.density = Math.max(1f, context.getResources().getDisplayMetrics().density);
        this.slopPx = FbSpecGen.FLICK_SLOP_DP * density;
        this.status = OrbStatusReader.read(context);
        this.holdDragRunnable = () -> {
            if (touchMode != MODE_IDLE) return;
            touchMode = MODE_DRAG;
            tuckArmed = false;
            hapticTick(true);
            invalidate();
            this.listener.onDragStart(lastRawX, lastRawY);
        };
        textPaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        textPaint.setTextAlign(Paint.Align.CENTER);
    }

    public int desiredWidthPx() {
        return Math.round((tucked ? FbSpecGen.CAPSULE_WIDTH_DP : FbSpecGen.ORB_DIAMETER_DP) * density);
    }

    public int desiredHeightPx() {
        return Math.round((tucked ? FbSpecGen.CAPSULE_HEIGHT_DP : FbSpecGen.ORB_DIAMETER_DP) * density);
    }

    public void setStatus(OrbStatusReader.Snapshot snapshot) {
        if (snapshot != null) {
            this.status = snapshot;
            invalidate();
        }
    }

    public void setFanOpen(boolean open) {
        if (this.fanOpen != open) {
            this.fanOpen = open;
            invalidate();
        }
    }

    public void setEdgeState(boolean leftEdge, boolean tucked) {
        this.leftEdge = leftEdge;
        this.tucked = tucked;
        invalidate();
    }

    public boolean isTucked() {
        return tucked;
    }

    @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        super.onLayout(changed, left, top, right, bottom);
        int w = right - left;
        int h = bottom - top;
        if (w > 0 && h > 0) {
            setSystemGestureExclusionRects(Collections.singletonList(new Rect(0, 0, w, h)));
        }
    }

    @Override public boolean onTouchEvent(MotionEvent ev) {
        float rx = ev.getRawX();
        float ry = ev.getRawY();
        switch (ev.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downRawX = rx;
                downRawY = ry;
                lastRawX = rx;
                lastRawY = ry;
                touchMode = MODE_IDLE;
                tuckArmed = false;
                handler.removeCallbacks(holdDragRunnable);
                handler.postDelayed(holdDragRunnable, HOLD_TO_DRAG_MS);
                invalidate();
                return true;

            case MotionEvent.ACTION_MOVE:
                lastRawX = rx;
                lastRawY = ry;
                if (touchMode == MODE_DRAG) {
                    listener.onDragMove(rx, ry);
                    return true;
                }
                if (touchMode == MODE_FLICK) {
                    listener.onFlickMove(rx, ry);
                    return true;
                }
                if (touchMode == MODE_TUCKED_ACTION) {
                    return true;
                }
                float dx = rx - downRawX;
                float dy = ry - downRawY;
                float dist = (float) Math.hypot(dx, dy);
                if (dist > slopPx) {
                    handler.removeCallbacks(holdDragRunnable);
                    float inwardDx = leftEdge ? dx : -dx;
                    if (!tucked && !fanOpen && inwardDx < -FbSpecGen.OUTWARD_TUCK_DP * density && Math.abs(dy) < 26f * density) {
                        tuckArmed = true;
                        touchMode = MODE_TUCKED_ACTION;
                        hapticTick(false);
                        invalidate();
                        listener.onTuckRequested(true);
                    } else {
                        touchMode = MODE_FLICK;
                        tuckArmed = false;
                        hapticTick(false);
                        listener.onFlickStart(rx, ry);
                        listener.onFlickMove(rx, ry);
                    }
                }
                return true;

            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                handler.removeCallbacks(holdDragRunnable);
                boolean canceled = ev.getActionMasked() == MotionEvent.ACTION_CANCEL;
                int prevMode = touchMode;
                touchMode = MODE_IDLE;
                tuckArmed = false;
                invalidate();
                if (prevMode == MODE_DRAG) {
                    listener.onDragEnd(rx, ry);
                } else if (prevMode == MODE_FLICK) {
                    listener.onFlickEnd(rx, ry, canceled);
                } else if (prevMode == MODE_IDLE && !canceled) {
                    hapticTick(false);
                    listener.onTap();
                }
                return true;
            default:
                return super.onTouchEvent(ev);
        }
    }

    @Override protected void onDraw(Canvas c) {
        int w = getWidth();
        int h = getHeight();
        if (w <= 0 || h <= 0) return;

        Date now = new Date();
        String hh = hourFmt.format(now);
        String mm = minFmt.format(now);
        if (tucked) {
            drawEdgeCapsule(c, w, h, hh, mm);
        } else {
            drawCircularOrb(c, w, h, hh, mm);
        }
    }

    private void drawEdgeCapsule(Canvas c, int w, int h, String hh, String mm) {
        float inset = 1.2f * density;
        RectF r = new RectF(inset, inset, w - inset, h - inset);
        float cr = Math.min(r.width(), r.height()) * 0.5f;

        paint.setStyle(Paint.Style.FILL);
        paint.setShader(new LinearGradient(r.left, r.top, r.right, r.bottom,
            touchMode == MODE_DRAG ? 0xF02E5CA8 : 0xEE222834,
            touchMode == MODE_DRAG ? 0xF5183060 : 0xF510141C,
            Shader.TileMode.CLAMP));
        c.drawRoundRect(r, cr, cr, paint);
        paint.setShader(null);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.2f * density);
        paint.setColor(fanOpen || touchMode == MODE_DRAG ? 0xFF7CC8FF : 0x707CC8FF);
        c.drawRoundRect(r, cr, cr, paint);

        float cx = r.centerX();
        float cy = r.centerY();
        textPaint.setTextSize(Math.max(8f * density, r.width() * 0.44f));
        Paint.FontMetrics fm = textPaint.getFontMetrics();
        float baseOff = -(fm.ascent + fm.descent) * 0.5f;
        textPaint.setColor(0xFFF8FAFC);
        c.drawText(hh, cx, cy - 5.2f * density + baseOff, textPaint);
        textPaint.setColor(0xFFCBD5E1);
        c.drawText(mm, cx, cy + 4.4f * density + baseOff, textPaint);

        // Compact battery bar at bottom of capsule
        float bw = r.width() * 0.58f;
        float bh = 2.2f * density;
        float by = r.bottom - 5.5f * density;
        RectF track = new RectF(cx - bw * 0.5f, by, cx + bw * 0.5f, by + bh);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0x38F2F6FC);
        c.drawRoundRect(track, bh * 0.5f, bh * 0.5f, paint);
        int bat = status != null ? status.batteryPct : 100;
        paint.setColor(batteryColor(bat, status != null && status.charging));
        c.drawRoundRect(new RectF(track.left, track.top, track.left + bw * bat / 100f, track.bottom),
            bh * 0.5f, bh * 0.5f, paint);
    }

    private void drawCircularOrb(Canvas c, int w, int h, String hh, String mm) {
        float d = Math.min(w, h);
        float cx = w * 0.5f;
        float cy = h * 0.5f;
        float radius = d * 0.5f - 2.0f * density;
        RectF sphere = new RectF(cx - radius, cy - radius, cx + radius, cy + radius);

        // Soft drop shadow
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0x40000000);
        c.drawCircle(cx, cy + 1.2f * density, radius, paint);

        // Obsidian glass body
        boolean dragGlow = touchMode == MODE_DRAG;
        paint.setShader(new LinearGradient(sphere.left, sphere.top, sphere.right, sphere.bottom,
            dragGlow ? 0xF02E5CA8 : 0xEC2A2E38,
            dragGlow ? 0xF6183060 : 0xF514171E,
            Shader.TileMode.CLAMP));
        c.drawCircle(cx, cy, radius, paint);
        paint.setShader(null);

        // Outer glass rim
        paint.setStyle(Paint.Style.STROKE);
        boolean activeRim = dragGlow || fanOpen || tuckArmed;
        paint.setStrokeWidth((activeRim ? 1.5f : 1.15f) * density);
        paint.setColor(activeRim ? 0xFF7CC8FF : 0x45FFFFFF);
        c.drawCircle(cx, cy, radius, paint);

        if (fanOpen) {
            OrbIconPainter.draw(c, OrbIconPainter.ICON_CLOSE, cx, cy, d * 0.36f, 0xFFF5F8FD);
            return;
        }

        int dimInk = 0x36F2F6FC;
        int primaryInk = 0xFFF2F6FC;
        float rOuter = radius * 0.84f;
        float rInner = radius * 0.65f;
        RectF outerRect = new RectF(cx - rOuter, cy - rOuter, cx + rOuter, cy + rOuter);
        RectF innerRect = new RectF(cx - rInner, cy - rInner, cx + rInner, cy + rInner);

        OrbStatusReader.Snapshot st = status != null ? status : OrbStatusReader.read(getContext());

        // 1. Left outer continuous arc: Screen Brightness (140° -> 220° bottom-left to top-left)
        float trackW = Math.max(1.5f * density, d * 0.036f);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeWidth(trackW);
        paint.setColor(dimInk);
        c.drawArc(outerRect, 140f, 80f, false, paint);
        if (st.brightnessPct > 0) {
            paint.setColor(primaryInk);
            c.drawArc(outerRect, 140f, 80f * Math.max(5f, st.brightnessPct) / 100f, false, paint);
        }

        // 2. Right outer 13 dots: Media Volume (+40° bottom-right -> -40° top-right)
        int litDots = st.volumeMuted ? 0 : (int) Math.ceil(st.volumePct * 13.0 / 100.0);
        float dotR = Math.max(0.9f * density, d * 0.019f);
        paint.setStyle(Paint.Style.FILL);
        for (int i = 0; i < 13; i++) {
            double rad = Math.toRadians(40.0 - 80.0 * i / 12.0);
            float px = cx + (float) (rOuter * Math.cos(rad));
            float py = cy + (float) (rOuter * Math.sin(rad));
            paint.setColor(i < litDots ? primaryInk : dimInk);
            c.drawCircle(px, py, dotR, paint);
        }

        // 3. Top 250° inner arc: Battery (145° clockwise over top to 35°)
        float arcW = Math.max(1.9f * density, d * 0.046f);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(arcW);
        paint.setColor(dimInk);
        c.drawArc(innerRect, 145f, 250f, false, paint);
        if (st.batteryPct > 0) {
            paint.setColor(batteryColor(st.batteryPct, st.charging));
            c.drawArc(innerRect, 145f, 250f * st.batteryPct / 100f, false, paint);
        }

        // 4. Bottom 5 dots: Network status (5 cyan/white dots online, 5 red dots offline)
        float sigR = Math.max(1.1f * density, d * 0.022f);
        paint.setStyle(Paint.Style.FILL);
        int netColor = st.networkConnected ? (st.wifiConnected ? 0xFF7DD3FC : primaryInk) : 0xFFEF5350;
        int litNet = st.networkConnected ? 5 : 5;
        for (int i = 0; i < 5; i++) {
            double rad = Math.toRadians(130.0 - i * 20.0);
            float px = cx + (float) (rInner * Math.cos(rad));
            float py = cy + (float) (rInner * Math.sin(rad));
            paint.setColor(i < litNet ? netColor : dimInk);
            c.drawCircle(px, py, sigR, paint);
        }

        // 5. Center 2-line 24H zero-padded clock
        textPaint.setTextSize(Math.max(8.5f * density, d * 0.215f));
        Paint.FontMetrics fm = textPaint.getFontMetrics();
        float baseOff = -(fm.ascent + fm.descent) * 0.5f;
        float vShift = d * 0.102f;
        textPaint.setColor(primaryInk);
        c.drawText(hh, cx, cy - vShift + baseOff, textPaint);
        textPaint.setColor(0xFFCBD5E1);
        c.drawText(mm, cx, cy + vShift + baseOff, textPaint);
    }

    private static int batteryColor(int pct, boolean charging) {
        if (charging) return 0xFF6EDBA0;
        if (pct < 15) return 0xFFEF5350;
        if (pct < 25) return 0xFFF4C542;
        return 0xFFF2F6FC;
    }

    private void hapticTick(boolean strong) {
        if (!LauncherConfig.isHapticsEnabled(getContext())) return;
        performHapticFeedback(
            strong ? HapticFeedbackConstants.LONG_PRESS : HapticFeedbackConstants.CLOCK_TICK,
            HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING
        );
    }
}
