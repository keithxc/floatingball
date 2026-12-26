package com.keithxc.floatingball.orb;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import com.keithxc.floatingball.core.LauncherConfig;
import com.keithxc.floatingball.home.AppCatalogLoader;
import com.keithxc.floatingball.home.Spring1D;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Fullscreen translucent overlay rendering FloatingBall's 2-ring concentric radial fan:
 * - Ring 0 (inner): 5 fixed system hubs (Launcher, Control Panel, Screenshot, Last App, Back)
 * - Ring 1 (outer): up to 7 live open / recent apps with crisp circular app icons
 * Supports both 1-stroke press-slide-release flicks and tap-to-open interaction.
 */
public final class RadialFanOverlay extends View {
    public interface Listener {
        void onActionTriggered(String actionId);
        void onAppSelected(String packageName);
        void onDismissRequested();
    }

    private final Listener listener;
    private final float density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pillTextPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Spring1D revealSpring = new Spring1D(0f, 440f, 29f);
    private final Map<String, Drawable> slotIcons = new HashMap<>();

    private RadialFanLayout.LayoutResult layout;
    private boolean flickMode = false;
    private int highlightedIndex = RadialFanLayout.HIT_OUTSIDE;
    private boolean centerHighlighted = false;
    private long lastFrameMs = 0L;
    private boolean animating = false;

    public RadialFanOverlay(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        this.density = Math.max(1f, context.getResources().getDisplayMetrics().density);
        setFocusable(true);
        setFocusableInTouchMode(true);
        textPaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        textPaint.setTextAlign(Paint.Align.CENTER);
        pillTextPaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        pillTextPaint.setTextAlign(Paint.Align.CENTER);
        pillTextPaint.setTextSize(12.5f * density);
    }

    public void configure(
        float anchorX, float anchorY,
        int screenW, int screenH,
        int safeTop, int safeBottom,
        boolean leftEdge,
        List<RecentAppsTracker.AppEntry> recentApps,
        boolean isFlickMode
    ) {
        this.flickMode = isFlickMode;
        this.highlightedIndex = RadialFanLayout.HIT_OUTSIDE;
        this.centerHighlighted = false;
        slotIcons.clear();

        List<RadialFanLayout.SlotSpec> inner = RadialFanLayout.defaultInnerSpecs();
        List<RadialFanLayout.SlotSpec> outer = new ArrayList<>();
        if (recentApps != null) {
            int count = Math.min(RadialFanLayout.MAX_OUTER_APPS, recentApps.size());
            for (int i = 0; i < count; i++) {
                RecentAppsTracker.AppEntry app = recentApps.get(i);
                int ring = i < RadialFanLayout.RING1_CAPACITY
                    ? RadialFanLayout.RING_OUTER : RadialFanLayout.RING_OUTER_2;
                outer.add(new RadialFanLayout.SlotSpec(
                    ring, "app:" + app.packageName, app.label, 0xFF7CC8FF, app.packageName
                ));
                Drawable cloned = AppCatalogLoader.cloneForView(getContext(), app.icon);
                if (cloned != null) slotIcons.put(app.packageName, cloned);
            }
        }

        layout = RadialFanLayout.compute(
            anchorX, anchorY, screenW, screenH, safeTop, safeBottom, density, leftEdge, inner, outer
        );

        revealSpring.snap(isFlickMode ? 0.55f : 0.02f);
        revealSpring.target = 1f;
        lastFrameMs = SystemClock.uptimeMillis();
        animating = true;
        invalidate();
    }

    public void updateFlickPointer(float rawX, float rawY) {
        if (layout == null) return;
        int hit = RadialFanLayout.hitTest(layout, rawX, rawY, true);
        applyHitState(hit);
    }

    public void commitFlick(float rawX, float rawY, boolean canceled) {
        if (canceled || layout == null) {
            listener.onDismissRequested();
            return;
        }
        int hit = RadialFanLayout.hitTest(layout, rawX, rawY, true);
        dispatchHit(hit);
    }

    @Override public boolean onTouchEvent(MotionEvent ev) {
        if (flickMode || layout == null) return false;
        float x = ev.getRawX();
        float y = ev.getRawY();
        switch (ev.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_MOVE:
                applyHitState(RadialFanLayout.hitTest(layout, x, y, false));
                return true;
            case MotionEvent.ACTION_UP:
                dispatchHit(RadialFanLayout.hitTest(layout, x, y, false));
                return true;
            case MotionEvent.ACTION_CANCEL:
                listener.onDismissRequested();
                return true;
            default:
                return true;
        }
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_UP) {
            listener.onDismissRequested();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    private void applyHitState(int hit) {
        boolean nextCenter = hit == RadialFanLayout.HIT_CENTER_CANCEL;
        int nextSlot = hit >= 0 ? hit : RadialFanLayout.HIT_OUTSIDE;
        if (nextSlot != highlightedIndex || nextCenter != centerHighlighted) {
            highlightedIndex = nextSlot;
            centerHighlighted = nextCenter;
            if (nextSlot >= 0 && LauncherConfig.isHapticsEnabled(getContext())) {
                performHapticFeedback(
                    HapticFeedbackConstants.CLOCK_TICK,
                    HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING
                );
            }
            invalidate();
        }
    }

    private void dispatchHit(int hit) {
        if (hit >= 0 && layout != null && hit < layout.slots.size()) {
            RadialFanLayout.SlotSpec spec = layout.slots.get(hit).spec;
            if (spec.packageName != null) {
                listener.onAppSelected(spec.packageName);
            } else {
                listener.onActionTriggered(spec.id);
            }
        } else {
            listener.onDismissRequested();
        }
    }

    @Override protected void onDraw(Canvas c) {
        if (layout == null) return;
        stepRevealSpring();
        float p = Math.max(0f, Math.min(1.06f, revealSpring.value));
        if (p <= 0.01f) return;

        int w = getWidth();
        int h = getHeight();
        float ox = layout.originX;
        float oy = layout.originY;

        // 1. Soft dark focus backdrop centered around the fan so slots stay legible over bright apps
        float maxR = layout.hasOuter2Ring ? layout.outer2Radius
            : (layout.hasOuterRing ? layout.outerRadius : layout.innerRadius);
        float haloR = maxR + 54f * density;
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(new RadialGradient(
            ox, oy, haloR,
            new int[] { 0xC4080C14, 0x94080C14, 0x2A080C14, 0x00080C14 },
            new float[] { 0f, 0.62f, 0.88f, 1f },
            Shader.TileMode.CLAMP
        ));
        paint.setAlpha(Math.round(255f * Math.min(1f, p)));
        c.drawCircle(ox, oy, haloR, paint);
        paint.setShader(null);
        paint.setAlpha(255);

        // 2. Subtle concentric guide rings
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(0.9f * density);
        paint.setColor(0x227CC8FF);
        c.drawCircle(ox, oy, layout.innerRadius * p, paint);
        if (layout.hasOuterRing) {
            paint.setColor(0x187CC8FF);
            c.drawCircle(ox, oy, layout.outerRadius * p, paint);
        }
        if (layout.hasOuter2Ring) {
            paint.setColor(0x127CC8FF);
            c.drawCircle(ox, oy, layout.outer2Radius * p, paint);
        }

        // 3. Bearing ray in flick mode or active highlight
        if (highlightedIndex >= 0 && highlightedIndex < layout.slots.size()) {
            RadialFanLayout.PlacedSlot hi = layout.slots.get(highlightedIndex);
            float tx = ox + (hi.cx - ox) * p;
            float ty = oy + (hi.cy - oy) * p;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeWidth(2.4f * density);
            paint.setColor(0xAA7CC8FF);
            c.drawLine(ox, oy, tx, ty, paint);
        }

        // 4. Center cancel orb indicator (flush with 38dp underlying Status Orb)
        float centerR = (centerHighlighted ? 20.5f : 19f) * density;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(centerHighlighted ? 0xE83A1822 : 0xE6141820);
        c.drawCircle(ox, oy, centerR, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.25f * density);
        paint.setColor(centerHighlighted ? 0xFFFF5F57 : 0xAA7CC8FF);
        c.drawCircle(ox, oy, centerR, paint);
        OrbIconPainter.draw(c, OrbIconPainter.ICON_CLOSE, ox, oy, 13.5f * density,
            centerHighlighted ? 0xFFFF8A84 : 0xFFF1F5F9);

        // 5. Render Ring 0 (inner system hubs) + Ring 1 (outer recent open apps)
        for (int i = 0; i < layout.slots.size(); i++) {
            RadialFanLayout.PlacedSlot slot = layout.slots.get(i);
            boolean hi = i == highlightedIndex;
            float cx = ox + (slot.cx - ox) * p;
            float cy = oy + (slot.cy - oy) * p;
            float r = slot.radius * (0.45f + 0.55f * Math.min(1f, p)) * (hi ? 1.15f : 1.0f);
            drawSlot(c, slot, cx, cy, r, hi);
        }

        // 6. Floating high-contrast callout pill for the active slot (or gentle tip when opened)
        String callout = resolveCalloutText();
        if (!callout.isEmpty()) {
            drawCalloutPill(c, w, h, callout);
        }

        if (animating) postInvalidateOnAnimation();
    }

    private void drawSlot(Canvas c, RadialFanLayout.PlacedSlot slot, float cx, float cy, float r, boolean hi) {
        // Soft shadow
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0x52000000);
        c.drawCircle(cx, cy + 1.5f * density, r, paint);

        // Obsidian capsule background
        paint.setShader(new LinearGradient(
            cx - r, cy - r, cx + r, cy + r,
            hi ? 0xF5253A5C : 0xEC222733,
            hi ? 0xFA142238 : 0xF412161E,
            Shader.TileMode.CLAMP
        ));
        c.drawCircle(cx, cy, r, paint);
        paint.setShader(null);

        // Rim highlight
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth((hi ? 1.8f : 1.0f) * density);
        paint.setColor(hi ? 0xFF7CC8FF : (slot.spec.packageName != null ? 0x4894A3B8 : 0x45FFFFFF));
        c.drawCircle(cx, cy, r, paint);

        if (slot.spec.packageName != null) {
            Drawable icon = slotIcons.get(slot.spec.packageName);
            if (icon != null) {
                int half = Math.round(r * 0.78f);
                c.save();
                Path clip = new Path();
                clip.addCircle(cx, cy, r * 0.82f, Path.Direction.CW);
                c.clipPath(clip);
                icon.setBounds(Math.round(cx) - half, Math.round(cy) - half,
                    Math.round(cx) + half, Math.round(cy) + half);
                icon.draw(c);
                c.restore();
            } else {
                drawTinyLabel(c, shortBadge(slot.spec.label), cx, cy, 8.5f * density, 0xFFF1F5F9);
            }
        } else {
            int iconColor = hi ? 0xFFFFFFFF : slot.spec.accentColor;
            OrbIconPainter.draw(c, slot.spec.id, cx, cy - 3.0f * density, r * 0.80f, iconColor);
            drawTinyLabel(c, shortActionName(slot.spec.label), cx, cy + r * 0.56f, 6.8f * density,
                hi ? 0xFFFFFFFF : 0xFFB8C4D6);
        }
    }

    private void drawTinyLabel(Canvas c, String text, float cx, float cy, float sizePx, int color) {
        textPaint.setTextSize(sizePx);
        textPaint.setColor(color);
        Paint.FontMetrics fm = textPaint.getFontMetrics();
        c.drawText(text, cx, cy - (fm.ascent + fm.descent) * 0.5f, textPaint);
    }

    private void drawCalloutPill(Canvas c, int w, int h, String text) {
        float textW = pillTextPaint.measureText(text);
        float pillW = Math.min(w - 32f * density, Math.max(76f * density, textW + 28f * density));
        float pillH = 30f * density;

        float maxR = layout.hasOuter2Ring ? layout.outer2Radius
            : (layout.hasOuterRing ? layout.outerRadius : layout.innerRadius);
        float topMost = layout.originY - maxR - 24f * density;
        float py = topMost > 70f * density ? (topMost - pillH - 10f * density) : (layout.originY + maxR + 30f * density);
        py = Math.max(48f * density, Math.min(h - pillH - 42f * density, py));
        float px = Math.max(16f * density, Math.min(w - pillW - 16f * density, w * 0.5f - pillW * 0.5f));

        RectF rect = new RectF(px, py, px + pillW, py + pillH);
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xEA12161E);
        c.drawRoundRect(rect, pillH * 0.5f, pillH * 0.5f, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.2f * density);
        paint.setColor(centerHighlighted ? 0xAAFF5F57 : 0x887CC8FF);
        c.drawRoundRect(rect, pillH * 0.5f, pillH * 0.5f, paint);

        pillTextPaint.setColor(centerHighlighted ? 0xFFFF9B96 : 0xFFF8FAFC);
        Paint.FontMetrics fm = pillTextPaint.getFontMetrics();
        c.drawText(text, rect.centerX(), rect.centerY() - (fm.ascent + fm.descent) * 0.5f, pillTextPaint);
    }

    private String resolveCalloutText() {
        if (centerHighlighted) return "取消";
        if (highlightedIndex >= 0 && layout != null && highlightedIndex < layout.slots.size()) {
            RadialFanLayout.SlotSpec spec = layout.slots.get(highlightedIndex).spec;
            return spec.packageName != null ? ("切换 · " + spec.label) : spec.label;
        }
        return flickMode ? "滑向内环功能或外环最近应用" : "";
    }

    private static String shortActionName(String label) {
        if ("启动器".equals(label)) return "启动";
        if ("控制面板".equals(label)) return "控制";
        if ("上一应用".equals(label)) return "切换";
        if ("通知栏".equals(label)) return "通知";
        return label;
    }

    private static String shortBadge(String label) {
        if (label == null || label.isEmpty()) return "?";
        return label.length() <= 2 ? label : label.substring(0, 2);
    }

    private void stepRevealSpring() {
        if (!animating) return;
        long now = SystemClock.uptimeMillis();
        float dt = Math.max(0.001f, Math.min(0.032f, (now - lastFrameMs) / 1000f));
        lastFrameMs = now;
        animating = revealSpring.step(dt, 0.003f, 0.02f);
    }
}
