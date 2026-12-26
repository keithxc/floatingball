package com.keithxc.floatingball.orb;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/** Crisp circular liquid-glass button/badge mirroring PC SmoothCircleButton / SmoothCircleBadge. */
final class CircleIconView extends View {
    private final float dp;
    private final String iconId;
    private final float iconSizePx;
    private int fillColor;
    private int rimColor;
    private int fgColor;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    CircleIconView(Context ctx, String iconId, int fillColor, int rimColor, int fgColor, float iconSizePx) {
        super(ctx);
        this.dp = Math.max(1f, ctx.getResources().getDisplayMetrics().density);
        this.iconId = iconId;
        this.fillColor = fillColor;
        this.rimColor = rimColor;
        this.fgColor = fgColor;
        this.iconSizePx = iconSizePx;
    }

    void setColors(int fill, int rim, int fg) {
        this.fillColor = fill;
        this.rimColor = rim;
        this.fgColor = fg;
        invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        float cx = getWidth() * 0.5f;
        float cy = getHeight() * 0.5f;
        float r = Math.min(cx, cy) - 0.8f * dp;
        if ((fillColor >>> 24) > 0) {
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(fillColor);
            c.drawCircle(cx, cy, r, paint);
        }
        if ((rimColor >>> 24) > 0) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp);
            paint.setColor(rimColor);
            c.drawCircle(cx, cy, r, paint);
        }
        OrbIconPainter.draw(c, iconId, cx, cy, iconSizePx, fgColor);
    }
}
