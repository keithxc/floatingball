package com.keithxc.floatingball.orb;

import android.accessibilityservice.AccessibilityService;
import android.content.Context;
import android.provider.Settings;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;
import com.keithxc.floatingball.core.LauncherConfig;

/**
 * Minimal reboot-persistent AccessibilityService powering:
 * 1) Real-time open/recent app MRU tracking (package name only — zero screen/text reading)
 * 2) Native global actions (Screenshot, Back, Home, Recents, Notifications, Lock Screen)
 * 3) Automatic FloatingBall orb service recovery after reboot.
 */
public final class FloatingBallAccessibilityService extends AccessibilityService {
    private static volatile FloatingBallAccessibilityService instance;

    @Override protected void onServiceConnected() {
        super.onServiceConnected();
        instance = this;
        RecentAppsTracker.get().seedFromUsageIfNeeded(this, false);
        if (LauncherConfig.isOrbEnabled(this)) {
            OrbOverlayService.reattachOrStartSafe(this);
        }
    }

    @Override public void onAccessibilityEvent(AccessibilityEvent event) {
        if (event == null) return;
        if (event.getEventType() != AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED) return;
        CharSequence pkgCs = event.getPackageName();
        if (pkgCs == null || pkgCs.length() == 0) return;
        RecentAppsTracker.get().onWindowPackageChanged(this, pkgCs.toString());
    }

    @Override public void onInterrupt() {}

    @Override public void onDestroy() {
        if (instance == this) instance = null;
        if (OrbOverlayService.isRunning()) {
            OrbOverlayService.reattachOrStartSafe(this);
        }
        super.onDestroy();
    }

    public static WindowManager getOverlayWindowManager() {
        FloatingBallAccessibilityService svc = instance;
        if (svc == null) return null;
        try {
            return (WindowManager) svc.getSystemService(WINDOW_SERVICE);
        } catch (Throwable ignored) {
            return null;
        }
    }

    public static boolean isConnected() {
        return instance != null;
    }

    public static boolean isEnabledInSettings(Context ctx) {
        if (isConnected()) return true;
        try {
            String enabled = Settings.Secure.getString(
                ctx.getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES
            );
            if (enabled == null || enabled.isEmpty()) return false;
            String target = ctx.getPackageName() + "/" + FloatingBallAccessibilityService.class.getName();
            String shortTarget = ctx.getPackageName() + "/.orb.FloatingBallAccessibilityService";
            return enabled.contains(target) || enabled.contains(shortTarget);
        } catch (Throwable ignored) {
            return false;
        }
    }

    public static boolean performAction(int globalAction) {
        FloatingBallAccessibilityService svc = instance;
        if (svc == null) return false;
        try {
            return svc.performGlobalAction(globalAction);
        } catch (Throwable ignored) {
            return false;
        }
    }

    public static boolean takeScreenshot() {
        return performAction(GLOBAL_ACTION_TAKE_SCREENSHOT);
    }

    public static boolean goBack() {
        return performAction(GLOBAL_ACTION_BACK);
    }

    public static boolean goHome() {
        return performAction(GLOBAL_ACTION_HOME);
    }

    public static boolean openRecents() {
        return performAction(GLOBAL_ACTION_RECENTS);
    }

    public static boolean openNotifications() {
        return performAction(GLOBAL_ACTION_NOTIFICATIONS);
    }

    public static boolean openQuickSettings() {
        return performAction(GLOBAL_ACTION_QUICK_SETTINGS);
    }

    public static boolean lockScreen() {
        return performAction(GLOBAL_ACTION_LOCK_SCREEN);
    }
}
