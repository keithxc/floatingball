package com.keithxc.floatingball.home;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import com.keithxc.floatingball.core.LauncherConfig;
import com.keithxc.floatingball.home.AppIndex.AppItem;
import com.keithxc.floatingball.home.AppIndex.LetterBucket;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Dual-edge (Left + Right) A-Z spring wave scrubber aligned with FloatingBall's AlphabetWaveRail:
 * - Both left and right frosted rails stay docked flush to the screen edges for symmetric one-handed use.
 * - Touch either edge to expand the elastic Spring1D wave inward, pull further inward to lock a letter,
 *   slide past center to cancel, or release to stay highlighted inside the full scrollable list.
 */
public final class AlphabetWaveBar extends View {
    public interface Listener {
        void onScrubUpdate(char letter, List<AppItem> bucketApps, int appIndex, boolean lockedLetter, boolean cancelled);
        void onScrubBrowse(char letter, List<AppItem> bucketApps, int appIndex, boolean quickTap);
        void onScrubCancel();
    }

    interface IconLookup {
        Drawable iconFor(AppItem item);
    }

    private static final int COLOR_AMBER = 0xFFFBBF24;
    private static final int COLOR_TEAL = 0xFF5EEAD4;
    private static final int COLOR_SLATE = 0xFF94A3B8;
    private static final long QUICK_TAP_MAX_MS = 175L;

    private final Listener listener;
    private final IconLookup iconLookup;
    private final WavePreviewPillRenderer pillRenderer;
    private final float dp;
    private final float railTouchWidthPx;
    private final float lockGearOffsetPx;
    private final float waveSigmaPx;
    private final float waveMaxShiftPx;
    private final float quickTapMaxDistPx;
    private final float railTrackWidthPx;

    private final List<LetterBucket> buckets = new ArrayList<>();
    private final Paint trackFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint trackStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint railTextPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint waveGlowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF trackRect = new RectF();

    private final Spring1D ampSpring = new Spring1D(0f, 500f, 22f);
    private final Spring1D axisSpring = new Spring1D(0f, 620f, 34f);
    private final Spring1D pillAxisSpring = new Spring1D(0f, 380f, 25f);
    private final Spring1D pillPopSpring = new Spring1D(1f, 520f, 20f);
    private boolean springRunning = false;
    private boolean axisSeeded = false;
    private boolean releasing = false;
    private long lastFrameNanos = 0L;

    private boolean scrubbing = false;
    private boolean activeLeft = false;
    private final ScrubPointer pointer = new ScrubPointer();
    private boolean letterLocked = false;
    private boolean cancelled = false;
    private long downTimeMs = 0L;
    private float downX = 0f;
    private float downY = 0f;
    private float touchY = 0f;
    private float lockAnchorY = 0f;
    private int lockAnchorAppIdx = 0;

    private int activeBucketIdx = -1;
    private int activeAppIdx = -1;
    private int drawBucketIdx = -1;
    private int drawAppIdx = -1;
    private boolean drawLeft = false;
    private boolean drawLocked = false;
    private boolean drawCancelled = false;
    private char highlightedLetter = 0;

    private final Runnable springTick = this::stepSprings;

    public AlphabetWaveBar(Context context, Listener listener) {
        this(context, listener, item -> item != null ? item.icon : null);
    }

    AlphabetWaveBar(Context context, Listener listener, IconLookup iconLookup) {
        super(context);
        this.listener = listener;
        this.iconLookup = iconLookup;
        this.dp = Math.max(1f, context.getResources().getDisplayMetrics().density);
        this.pillRenderer = new WavePreviewPillRenderer(dp);
        this.railTouchWidthPx = 36f * dp;
        this.lockGearOffsetPx = 50f * dp;
        this.waveSigmaPx = 40f * dp;
        this.waveMaxShiftPx = 24f * dp;
        this.quickTapMaxDistPx = 10f * dp;
        this.railTrackWidthPx = 20f * dp;

        setHapticFeedbackEnabled(true);
        trackFillPaint.setStyle(Paint.Style.FILL);
        trackStrokePaint.setStyle(Paint.Style.STROKE);
        trackStrokePaint.setStrokeWidth(Math.max(1f, 0.75f * dp));
        railTextPaint.setTypeface(Typeface.MONOSPACE);
        railTextPaint.setFakeBoldText(true);
        railTextPaint.setTextAlign(Paint.Align.CENTER);
        waveGlowPaint.setStyle(Paint.Style.FILL);
    }

    public void setBuckets(List<LetterBucket> newBuckets) {
        boolean wasScrubbing = scrubbing;
        resetScrub(false);
        buckets.clear();
        if (newBuckets != null) buckets.addAll(newBuckets);
        if (buckets.isEmpty()) highlightedLetter = 0;
        if (wasScrubbing) listener.onScrubCancel();
        invalidate();
    }

    public void setHighlightedLetter(char letter) {
        if (highlightedLetter == letter) return;
        highlightedLetter = letter;
        invalidate();
    }

    public void cancelActiveScrub() {
        if (!scrubbing) {
            snapSpringsHidden();
            return;
        }
        resetScrub(false);
        listener.onScrubCancel();
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        super.onLayout(changed, left, top, right, bottom);
        if (Build.VERSION.SDK_INT >= 29 && getWidth() > 0 && getHeight() > 0) {
            // Reserve a 200dp thumb-zone gesture exclusion band on both edges so inward Gear-2 lock
            // pulls cleanly without accidentally triggering Android's system edge Back gesture.
            int bandH = Math.min(getHeight(), Math.round(196f * dp));
            int bandTop = Math.max(0, (getHeight() - bandH) / 2);
            int stripW = Math.round(railTouchWidthPx);
            setSystemGestureExclusionRects(Arrays.asList(
                new Rect(0, bandTop, stripW, bandTop + bandH),
                new Rect(Math.max(0, getWidth() - stripW), bandTop, getWidth(), bandTop + bandH)
            ));
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        stopSpringLoop();
        super.onDetachedFromWindow();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (buckets.isEmpty()) return false;
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) pointer.begin(event.getPointerId(0));
        if (action == MotionEvent.ACTION_POINTER_UP
                && pointer.ends(event.getPointerId(event.getActionIndex()))) {
            boolean active = scrubbing;
            resetScrub(false);
            if (active) listener.onScrubCancel();
            return active;
        }
        int index = event.findPointerIndex(pointer.id());
        if (action == MotionEvent.ACTION_CANCEL || index < 0) {
            boolean active = scrubbing;
            resetScrub(false);
            if (active) listener.onScrubCancel();
            return active;
        }
        float x = event.getX(index);
        float y = event.getY(index);

        switch (action) {
            case MotionEvent.ACTION_DOWN:
                boolean hitLeft = x <= railTouchWidthPx;
                boolean hitRight = x >= getWidth() - railTouchWidthPx;
                if (!hitLeft && !hitRight) return false;
                activeLeft = hitLeft && !hitRight;
                scrubbing = true;
                releasing = false;
                letterLocked = false;
                cancelled = false;
                downTimeMs = event.getEventTime();
                downX = x;
                downY = touchY = y;
                activeBucketIdx = -1;
                activeAppIdx = -1;
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
                updateSelectionFromTouch(x, y, true);
                invalidate();
                return true;

            case MotionEvent.ACTION_MOVE:
                if (!scrubbing) return false;
                touchY = y;
                updateSelectionFromTouch(x, y, false);
                invalidate();
                return true;

            case MotionEvent.ACTION_UP:
                if (!scrubbing) return false;
                touchY = y;
                updateSelectionFromTouch(x, y, false);
                finishScrub(event.getEventTime(), x, y);
                return true;

            default:
                return scrubbing;
        }
    }

    private void updateSelectionFromTouch(float x, float y, boolean isBegin) {
        float w = getWidth();
        float h = getHeight();
        boolean nowCancelled = HomeLogic.isRailCancelZone(x, y, w, h, activeLeft);
        float inwardDist = activeLeft ? x : (w - x);
        boolean wantLock = !nowCancelled && (inwardDist >= lockGearOffsetPx);

        if (nowCancelled != cancelled) {
            cancelled = nowCancelled;
            triggerHaptic(HapticFeedbackConstants.CLOCK_TICK);
        }

        int prevBucket = activeBucketIdx;
        int prevApp = activeAppIdx;
        boolean prevLocked = letterLocked;

        if (!wantLock) {
            letterLocked = false;
            int bIdx = HomeLogic.railBucket(y, h, buckets.size());
            LetterBucket bucket = buckets.get(bIdx);
            int aIdx = HomeLogic.railApp(y, h, buckets.size(), bucket.apps.size());
            activeBucketIdx = bIdx;
            activeAppIdx = aIdx;
        } else {
            if (!letterLocked || activeBucketIdx < 0 || activeBucketIdx >= buckets.size()) {
                if (activeBucketIdx < 0 || activeBucketIdx >= buckets.size()) {
                    activeBucketIdx = HomeLogic.railBucket(y, h, buckets.size());
                    activeAppIdx = 0;
                }
                letterLocked = true;
                lockAnchorY = y;
                lockAnchorAppIdx = Math.max(0, activeAppIdx);
                triggerHaptic(HapticFeedbackConstants.CLOCK_TICK);
            }
            LetterBucket bucket = buckets.get(activeBucketIdx);
            activeAppIdx = HomeLogic.fineApp(lockAnchorAppIdx, y - lockAnchorY, bucket.apps.size());
        }

        boolean selectionChanged = activeBucketIdx != prevBucket
            || activeAppIdx != prevApp
            || letterLocked != prevLocked;
        if (!cancelled && (activeBucketIdx != prevBucket || activeAppIdx != prevApp)) {
            triggerHaptic(activeBucketIdx != prevBucket
                ? HapticFeedbackConstants.VIRTUAL_KEY
                : HapticFeedbackConstants.CLOCK_TICK);
        }

        drawBucketIdx = activeBucketIdx;
        drawAppIdx = activeAppIdx;
        drawLeft = activeLeft;
        drawLocked = letterLocked;
        drawCancelled = cancelled;
        updateWaveSprings(isBegin, selectionChanged);

        if (activeBucketIdx >= 0 && activeBucketIdx < buckets.size()) {
            LetterBucket bucket = buckets.get(activeBucketIdx);
            listener.onScrubUpdate(bucket.letter, bucket.apps, activeAppIdx, letterLocked, cancelled);
        }
    }

    private void updateWaveSprings(boolean isBegin, boolean selectionChanged) {
        float h = getHeight();
        float pad = HomeLogic.railPadding(h);
        float slot = buckets.isEmpty() ? 1f : (HomeLogic.railHeight(h) / buckets.size());
        float targetAxis = (drawLocked && drawBucketIdx >= 0)
            ? (pad + (drawBucketIdx + 0.5f) * slot)
            : touchY;

        if (!ValueAnimator.areAnimatorsEnabled()) {
            ampSpring.snap(1f);
            axisSpring.snap(targetAxis);
            pillAxisSpring.snap(targetAxis);
            pillPopSpring.snap(1f);
            axisSeeded = true;
            stopSpringLoop();
            return;
        }

        if (isBegin || releasing || !axisSeeded) {
            axisSpring.snap(targetAxis);
            pillAxisSpring.snap(targetAxis);
            axisSeeded = true;
            if (ampSpring.value < 0.05f) {
                ampSpring.value = 0f;
                ampSpring.velocity = 3.2f;
            }
            pillPopSpring.value = 0.90f;
            pillPopSpring.velocity = 2.8f;
        } else if (selectionChanged && !drawCancelled) {
            pillPopSpring.velocity = Math.min(pillPopSpring.velocity + 2.2f, 4.2f);
        }
        releasing = false;
        ampSpring.target = 1f;
        axisSpring.target = targetAxis;
        pillAxisSpring.target = targetAxis;
        pillPopSpring.target = 1f;
        startSpringLoop();
    }

    private void finishScrub(long upTimeMs, float x, float y) {
        long elapsed = upTimeMs - downTimeMs;
        float dist = (float) Math.hypot(x - downX, y - downY);
        int bIdx = activeBucketIdx;
        int aIdx = activeAppIdx;
        boolean wasCancelled = cancelled;
        resetScrub(true);

        if (wasCancelled || bIdx < 0 || bIdx >= buckets.size()) {
            listener.onScrubCancel();
            return;
        }
        LetterBucket bucket = buckets.get(bIdx);
        boolean quickTap = elapsed <= QUICK_TAP_MAX_MS && dist <= quickTapMaxDistPx;
        int targetIdx = quickTap ? 0 : Math.max(0, Math.min(Math.max(0, bucket.apps.size() - 1), aIdx));
        triggerHaptic(HapticFeedbackConstants.CLOCK_TICK);
        listener.onScrubBrowse(bucket.letter, bucket.apps, targetIdx, quickTap);
    }

    private void resetScrub(boolean animatedRelease) {
        if (scrubbing && getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
        scrubbing = false;
        pointer.reset();
        letterLocked = false;
        cancelled = false;
        activeBucketIdx = -1;
        activeAppIdx = -1;
        if (animatedRelease && ValueAnimator.areAnimatorsEnabled() && ampSpring.value > 0.02f) {
            releasing = true;
            ampSpring.target = 0f;
            pillPopSpring.target = 0.88f;
            startSpringLoop();
        } else {
            snapSpringsHidden();
        }
        invalidate();
    }

    private void snapSpringsHidden() {
        stopSpringLoop();
        releasing = false;
        axisSeeded = false;
        drawBucketIdx = -1;
        drawAppIdx = -1;
        drawLocked = false;
        drawCancelled = false;
        ampSpring.snap(0f);
        pillPopSpring.snap(1f);
        invalidate();
    }

    private void startSpringLoop() {
        if (springRunning) return;
        springRunning = true;
        lastFrameNanos = SystemClock.elapsedRealtimeNanos();
        postOnAnimation(springTick);
    }

    private void stopSpringLoop() {
        springRunning = false;
        removeCallbacks(springTick);
    }

    private void stepSprings() {
        if (!springRunning) return;
        long now = SystemClock.elapsedRealtimeNanos();
        float dt = Math.max(0.001f, Math.min(0.033f, (now - lastFrameNanos) / 1_000_000_000f));
        lastFrameNanos = now;

        boolean a = ampSpring.step(dt, 0.003f, 0.015f);
        boolean x = axisSpring.step(dt, 0.35f, 0.8f);
        boolean px = pillAxisSpring.step(dt, 0.35f, 0.8f);
        boolean pop = pillPopSpring.step(dt, 0.002f, 0.01f);

        if (releasing && !a && Math.abs(ampSpring.value) <= 0.01f) {
            snapSpringsHidden();
            return;
        }
        invalidate();
        if (a || x || px || pop) postOnAnimation(springTick);
        else springRunning = false;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (buckets.isEmpty()) return;

        float w = getWidth();
        float h = getHeight();
        float padTop = HomeLogic.railPadding(h);
        float usableH = HomeLogic.railHeight(h);
        float slotH = usableH / buckets.size();

        float amp = ampSpring.value;
        float ampVis = clamp(amp, 0f, 1.25f);
        boolean waveActive = (scrubbing || releasing) && ampVis > 0.01f && drawBucketIdx >= 0;

        float leftBaseX = railTrackWidthPx * 0.5f + dp;
        float rightBaseX = w - railTrackWidthPx * 0.5f - dp;
        float inactiveAlpha = waveActive ? clamp(1f - ampVis * 1.15f, 0.12f, 1f) : 1f;

        drawRailSide(canvas, h, padTop, usableH, slotH, leftBaseX, true,
            waveActive && drawLeft, waveActive && !drawLeft ? inactiveAlpha : 1f, amp, ampVis);
        drawRailSide(canvas, h, padTop, usableH, slotH, rightBaseX, false,
            waveActive && !drawLeft, waveActive && drawLeft ? inactiveAlpha : 1f, amp, ampVis);

        if (waveActive && drawBucketIdx >= 0 && drawBucketIdx < buckets.size()) {
            float clearance = railTrackWidthPx + waveMaxShiftPx + 12f * dp;
            float pillAxis = axisSeeded ? pillAxisSpring.value : touchY;
            pillRenderer.draw(canvas, w, h, clearance, pillAxis, amp, ampVis, pillPopSpring.value,
                buckets.get(drawBucketIdx), drawAppIdx, drawLeft, drawLocked, drawCancelled, iconLookup);
        }
    }

    private void drawRailSide(
        Canvas canvas, float h, float padTop, float usableH, float slotH, float baseX,
        boolean isLeft, boolean sideWaveActive, float overallAlpha, float amp, float ampVis
    ) {
        float idleAlpha = sideWaveActive ? clamp(1f - ampVis * 1.6f, 0f, 1f) : overallAlpha;
        if (idleAlpha > 0.02f) {
            float trackLeft = baseX - railTrackWidthPx * 0.5f;
            float trackTop = Math.max(2f * dp, padTop - 4f * dp);
            float trackBottom = Math.min(h - 2f * dp, padTop + usableH + 4f * dp);
            trackRect.set(trackLeft, trackTop, trackLeft + railTrackWidthPx, trackBottom);
            float rad = railTrackWidthPx * 0.5f;
            trackFillPaint.setColor(withAlpha(0xFFFFFF, Math.round(15f * idleAlpha)));
            trackStrokePaint.setColor(withAlpha(0xFFFFFF, Math.round(28f * idleAlpha)));
            canvas.drawRoundRect(trackRect, rad, rad, trackFillPaint);
            canvas.drawRoundRect(trackRect, rad, rad, trackStrokePaint);
        }

        float idleTextSize = clamp(slotH * 0.58f, 7.8f * dp, 10.5f * dp);
        float peakTextSize = idleTextSize * 1.75f;
        float refY = axisSeeded ? axisSpring.value : touchY;
        float dirSign = isLeft ? 1f : -1f;

        for (int i = 0; i < buckets.size(); i++) {
            LetterBucket b = buckets.get(i);
            float cy = padTop + (i + 0.5f) * slotH;
            float wave = 0f;
            if (sideWaveActive) {
                float dy = cy - refY;
                wave = (float) Math.exp(-(dy * dy) / (2f * waveSigmaPx * waveSigmaPx));
            }
            float effWave = wave * amp;
            float cx = baseX + dirSign * effWave * waveMaxShiftPx;
            boolean isActive = sideWaveActive && (i == drawBucketIdx);
            boolean isHighlighted = !sideWaveActive && highlightedLetter != 0 && b.letter == highlightedLetter;

            if (isActive && !drawCancelled && ampVis > 0.05f) {
                waveGlowPaint.setColor(withAlpha(COLOR_TEAL, Math.round(52f * Math.min(1f, ampVis))));
                float haloR = idleTextSize * 0.65f + (peakTextSize * 0.72f - idleTextSize * 0.65f) * ampVis;
                canvas.drawCircle(cx, cy, haloR, waveGlowPaint);
            } else if (isHighlighted) {
                waveGlowPaint.setColor(withAlpha(COLOR_TEAL, Math.round(68f * overallAlpha)));
                canvas.drawCircle(cx, cy, Math.max(7.5f * dp, idleTextSize * 0.78f), waveGlowPaint);
            }

            railTextPaint.setTextSize(idleTextSize + Math.max(0f, effWave) * (peakTextSize - idleTextSize));
            if (isActive) {
                railTextPaint.setColor(drawCancelled ? COLOR_SLATE : 0xFFFFFFFF);
            } else if (isHighlighted) {
                railTextPaint.setColor(withAlpha(0xFFFFFF, Math.round(255f * overallAlpha)));
            } else if (sideWaveActive && wave * ampVis > 0.25f) {
                railTextPaint.setColor(drawCancelled ? 0xFF64748B : COLOR_TEAL);
            } else if (b.letter == AppIndex.SECTION_PINNED) {
                railTextPaint.setColor(withAlpha(COLOR_AMBER, Math.round(255f * overallAlpha)));
            } else {
                railTextPaint.setColor(withAlpha(0xDAE4F0, Math.round(205f * overallAlpha)));
            }

            Paint.FontMetrics fm = railTextPaint.getFontMetrics();
            canvas.drawText(String.valueOf(b.letter), cx, cy - (fm.ascent + fm.descent) * 0.5f, railTextPaint);
        }
    }

    private void triggerHaptic(int constant) {
        if (LauncherConfig.isHapticsEnabled(getContext())) {
            performHapticFeedback(constant, HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING);
        }
    }

    private static int withAlpha(int rgb, int alpha) {
        return ((Math.max(0, Math.min(255, alpha)) & 0xFF) << 24) | (rgb & 0x00FFFFFF);
    }

    private static float clamp(float v, float min, float max) {
        return Math.max(min, Math.min(max, v));
    }
}
