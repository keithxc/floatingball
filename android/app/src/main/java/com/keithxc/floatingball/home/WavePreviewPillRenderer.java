package com.keithxc.floatingball.home;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.TextPaint;
import android.text.TextUtils;
import com.keithxc.floatingball.home.AppIndex.AppItem;
import com.keithxc.floatingball.home.AppIndex.LetterBucket;

/**
 * Renders FloatingBall's floating obsidian scrub preview pill with app icon badge,
 * elastic detent pop scaling, and state-colored stroke (Sky / Teal / Slate).
 */
final class WavePreviewPillRenderer {
    private static final int COLOR_SKY = 0xFF38BDF8;
    private static final int COLOR_TEAL = 0xFF5EEAD4;
    private static final int COLOR_SLATE = 0xFF94A3B8;

    private final float dp;
    private final Paint pillFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pillStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconWellFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconWellStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pillBadgePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint pillTitlePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint pillHintPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private final RectF pillRect = new RectF();
    private final RectF badgeRect = new RectF();
    private final Rect iconBounds = new Rect();

    WavePreviewPillRenderer(float dp) {
        this.dp = dp;
        pillFillPaint.setColor(0xF40E141C);
        pillFillPaint.setStyle(Paint.Style.FILL);
        pillStrokePaint.setStyle(Paint.Style.STROKE);
        pillStrokePaint.setStrokeWidth(1.4f * dp);
        iconWellFillPaint.setStyle(Paint.Style.FILL);
        iconWellStrokePaint.setStyle(Paint.Style.STROKE);
        iconWellStrokePaint.setStrokeWidth(Math.max(1f, dp));
        pillBadgePaint.setTypeface(Typeface.MONOSPACE);
        pillBadgePaint.setFakeBoldText(true);
        pillBadgePaint.setTextSize(16f * dp);
        pillBadgePaint.setTextAlign(Paint.Align.CENTER);
        pillTitlePaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        pillTitlePaint.setTextSize(13.5f * dp);
        pillHintPaint.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        pillHintPaint.setTextSize(9.5f * dp);
    }

    void draw(
        Canvas canvas, float w, float h, float clearance, float pillAxis,
        float amp, float ampVis, float popScale, LetterBucket bucket, int appIdx,
        boolean leftRail, boolean locked, boolean cancelled, AlphabetWaveBar.IconLookup iconLookup
    ) {
        float pillAlpha = clamp(amp * 1.25f, 0f, 1f);
        if (pillAlpha <= 0.02f) return;

        AppItem item = (!bucket.apps.isEmpty() && appIdx >= 0 && appIdx < bucket.apps.size())
            ? bucket.apps.get(appIdx)
            : null;
        int count = bucket.apps.size();
        int displayIdx = Math.max(1, Math.min(Math.max(1, count), appIdx + 1));

        String title = cancelled
            ? "取消"
            : (item != null ? item.label : String.valueOf(bucket.letter));
        String lockHint = leftRail ? "→ 右拉锁定" : "← 左拉锁定";
        String hint = cancelled
            ? "松手返回全部"
            : (locked
                ? ("已锁定 " + bucket.letter + " · " + displayIdx + "/" + count + " · 松手定位")
                : (bucket.letter + " · " + displayIdx + "/" + count + " · 松手定位 · " + lockHint));

        float pillH = 54f * dp;
        float pillW = clamp(w - clearance - 14f * dp, 170f * dp, 244f * dp);
        float left = leftRail
            ? Math.min(Math.max(10f * dp, clearance), Math.max(10f * dp, w - pillW - 10f * dp))
            : Math.max(10f * dp, w - clearance - pillW);
        float top = clamp(pillAxis - pillH * 0.5f, 8f * dp, Math.max(8f * dp, h - pillH - 8f * dp));
        pillRect.set(left, top, left + pillW, top + pillH);

        int alphaByte = Math.round(pillAlpha * 255f);
        float scale = clamp(popScale * (0.90f + 0.10f * Math.min(1.08f, ampVis)), 0.84f, 1.12f);

        canvas.save();
        canvas.scale(scale, scale, pillRect.centerX(), pillRect.centerY());

        int accentColor = cancelled ? COLOR_SLATE : (locked ? COLOR_TEAL : COLOR_SKY);
        pillFillPaint.setAlpha(Math.round(pillAlpha * 244f));
        pillStrokePaint.setColor(withAlpha(accentColor, cancelled ? Math.round(pillAlpha * 140f) : alphaByte));
        canvas.drawRoundRect(pillRect, 13f * dp, 13f * dp, pillFillPaint);
        canvas.drawRoundRect(pillRect, 13f * dp, 13f * dp, pillStrokePaint);

        float badgeSide = 36f * dp;
        float badgeLeft = pillRect.left + 9f * dp;
        float badgeTop = pillRect.centerY() - badgeSide * 0.5f;
        badgeRect.set(badgeLeft, badgeTop, badgeLeft + badgeSide, badgeTop + badgeSide);
        iconWellFillPaint.setColor(withAlpha(0xFFFFFF, Math.round(pillAlpha * (cancelled ? 16f : 22f))));
        iconWellStrokePaint.setColor(withAlpha(cancelled ? 0xFFFFFF : COLOR_TEAL,
            Math.round(pillAlpha * (cancelled ? 28f : 76f))));
        canvas.drawRoundRect(badgeRect, 9f * dp, 9f * dp, iconWellFillPaint);
        canvas.drawRoundRect(badgeRect, 9f * dp, 9f * dp, iconWellStrokePaint);

        Drawable appIcon = (!cancelled && item != null) ? iconLookup.iconFor(item) : null;
        if (appIcon != null) {
            int inset = Math.round(3.5f * dp);
            iconBounds.set(
                Math.round(badgeRect.left) + inset, Math.round(badgeRect.top) + inset,
                Math.round(badgeRect.right) - inset, Math.round(badgeRect.bottom) - inset
            );
            appIcon.setBounds(iconBounds);
            appIcon.setAlpha(alphaByte);
            appIcon.draw(canvas);
            appIcon.setAlpha(255);
        } else {
            pillBadgePaint.setColor(withAlpha(cancelled ? COLOR_SLATE : COLOR_TEAL, alphaByte));
            Paint.FontMetrics bfm = pillBadgePaint.getFontMetrics();
            canvas.drawText(cancelled ? "×" : String.valueOf(bucket.letter),
                badgeRect.centerX(), badgeRect.centerY() - (bfm.ascent + bfm.descent) * 0.5f, pillBadgePaint);
        }

        float textLeft = badgeRect.right + 9f * dp;
        float textW = Math.max(12f * dp, pillRect.right - textLeft - 9f * dp);
        pillTitlePaint.setColor(withAlpha(cancelled ? 0xCBD5E1 : 0xFFFFFF, alphaByte));
        CharSequence elidedTitle = TextUtils.ellipsize(title, pillTitlePaint, textW, TextUtils.TruncateAt.END);
        canvas.drawText(elidedTitle, 0, elidedTitle.length(), textLeft, pillRect.top + 23f * dp, pillTitlePaint);

        pillHintPaint.setColor(withAlpha(accentColor, alphaByte));
        CharSequence elidedHint = TextUtils.ellipsize(hint, pillHintPaint, textW, TextUtils.TruncateAt.END);
        canvas.drawText(elidedHint, 0, elidedHint.length(), textLeft, pillRect.top + 41f * dp, pillHintPaint);
        canvas.restore();
    }

    private static int withAlpha(int rgb, int alpha) {
        return ((Math.max(0, Math.min(255, alpha)) & 0xFF) << 24) | (rgb & 0x00FFFFFF);
    }

    private static float clamp(float v, float min, float max) {
        return Math.max(min, Math.min(max, v));
    }
}
