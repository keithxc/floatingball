package com.keithxc.floatingball.orb;

import android.content.Context;
import android.graphics.Insets;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.WindowMetrics;

/**
 * Abstracts overlay window creation, automatically preferring TYPE_ACCESSIBILITY_OVERLAY
 * (when FloatingBallAccessibilityService is connected, so the orb stays visible even over
 * Android Settings and system dialogs like fooView) and falling back to TYPE_APPLICATION_OVERLAY.
 */
final class OverlayWindowHost {
    private final Context fallbackContext;
    private WindowManager boundWm;
    private int boundType = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY;

    OverlayWindowHost(Context serviceContext) {
        this.fallbackContext = serviceContext;
        refreshBinding();
    }

    boolean refreshBinding() {
        WindowManager prevWm = boundWm;
        int prevType = boundType;
        WindowManager a11yWm = FloatingBallAccessibilityService.getOverlayWindowManager();
        if (a11yWm != null) {
            boundWm = a11yWm;
            boundType = WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY;
        } else {
            boundWm = (WindowManager) fallbackContext.getSystemService(Context.WINDOW_SERVICE);
            boundType = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY;
        }
        return boundWm != prevWm || boundType != prevType;
    }

    boolean canShowOverlay() {
        return FloatingBallAccessibilityService.getOverlayWindowManager() != null
            || Settings.canDrawOverlays(fallbackContext);
    }

    boolean isUsingAccessibilityOverlay() {
        return boundType == WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY;
    }

    WindowManager.LayoutParams createParams(int width, int height, int flags) {
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            width, height, boundType, flags, PixelFormat.TRANSLUCENT
        );
        lp.gravity = Gravity.TOP | Gravity.START;
        lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        lp.setFitInsetsTypes(0);
        lp.setFitInsetsSides(0);
        return lp;
    }

    WindowManager.LayoutParams createFullscreenParams(int flags) {
        Rect b = screenBounds();
        return createParams(
            b.width(),
            b.height(),
            flags | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
        );
    }

    boolean addView(View view, WindowManager.LayoutParams lp) {
        if (boundWm == null || view == null) return false;
        try {
            boundWm.addView(view, lp);
            return true;
        } catch (Throwable ignored) {
            // If accessibility overlay failed transiently, retry once with APPLICATION_OVERLAY.
            if (boundType == WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY
                && Settings.canDrawOverlays(fallbackContext)) {
                boundWm = (WindowManager) fallbackContext.getSystemService(Context.WINDOW_SERVICE);
                boundType = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY;
                lp.type = boundType;
                try {
                    if (boundWm != null) {
                        boundWm.addView(view, lp);
                        return true;
                    }
                } catch (Throwable ignored2) {}
            }
            return false;
        }
    }

    void updateView(View view, WindowManager.LayoutParams lp) {
        if (boundWm == null || view == null || !view.isAttachedToWindow()) return;
        try { boundWm.updateViewLayout(view, lp); }
        catch (Throwable ignored) {}
    }

    void removeView(View view) {
        if (view == null) return;
        try {
            if (boundWm != null) boundWm.removeViewImmediate(view);
        } catch (Throwable ignored) {
            try {
                WindowManager fallbackWm = (WindowManager) fallbackContext.getSystemService(Context.WINDOW_SERVICE);
                if (fallbackWm != null) fallbackWm.removeViewImmediate(view);
            } catch (Throwable ignored2) {}
        }
    }

    Rect screenBounds() {
        WindowManager wm = boundWm != null
            ? boundWm
            : (WindowManager) fallbackContext.getSystemService(Context.WINDOW_SERVICE);
        if (wm == null) return new Rect(0, 0, 1080, 2400);
        return wm.getCurrentWindowMetrics().getBounds();
    }

    int[] safeVerticalInsets() {
        WindowManager wm = boundWm != null
            ? boundWm
            : (WindowManager) fallbackContext.getSystemService(Context.WINDOW_SERVICE);
        if (wm == null) return new int[] { 0, 0 };
        WindowMetrics metrics = wm.getCurrentWindowMetrics();
        Insets sys = metrics.getWindowInsets().getInsetsIgnoringVisibility(
            WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()
        );
        return new int[] { Math.max(0, sys.top), Math.max(0, sys.bottom) };
    }
}
