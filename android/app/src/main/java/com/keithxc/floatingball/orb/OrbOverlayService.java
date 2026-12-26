package com.keithxc.floatingball.orb;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.content.res.Configuration;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.view.View;
import android.view.WindowManager;
import android.widget.Toast;
import com.keithxc.floatingball.core.FbSpecGen;
import com.keithxc.floatingball.core.LauncherConfig;
import com.keithxc.floatingball.home.LauncherHomeActivity;
import com.keithxc.floatingball.home.Spring1D;
import com.keithxc.floatingball.home.WeatherClient;
import com.keithxc.floatingball.ui.SettingsActivity;
import java.util.List;

/**
 * Persistent ForegroundService managing the Android FloatingBall overlay ecosystem:
 * - Floating Status Orb (left/right edge docked, 120Hz spring snap, slim edge capsule morph)
 * - 2-Ring Concentric Radial Fan (5 core hubs + live recent/open app switcher)
 * - Floating Bento Control Panel (volume, brightness, media, torch, Wi-Fi, screenshot, lock)
 */
public final class OrbOverlayService extends Service
    implements OrbView.Listener, RadialFanOverlay.Listener, ControlPanelOverlay.Listener {
    public static final String ACTION_REFRESH = "com.keithxc.floatingball.orb.REFRESH";
    public static final String ACTION_REATTACH = "com.keithxc.floatingball.orb.REATTACH";
    public static final String ACTION_OPEN_FAN = "com.keithxc.floatingball.orb.OPEN_FAN";
    public static final String ACTION_OPEN_PANEL = "com.keithxc.floatingball.orb.OPEN_PANEL";
    public static final String ACTION_STOP = "com.keithxc.floatingball.orb.STOP";

    private static final String CHANNEL_ID = "floatingball_orb_channel";
    private static final int NOTIF_ID = 4201;
    private static volatile boolean running = false;

    private OverlayWindowHost windowHost;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private OrbView orbView;
    private WindowManager.LayoutParams orbParams;
    private RadialFanOverlay fanOverlay;
    private ControlPanelOverlay panelOverlay;

    private boolean leftEdge = false;
    private boolean tucked = false;
    private float dragOffsetX = 0f;
    private float dragOffsetY = 0f;
    private final Spring1D snapSpringX = new Spring1D(
        0f, FbSpecGen.SPRING_EDGE_SNAP_STIFFNESS, FbSpecGen.SPRING_EDGE_SNAP_DAMPING);
    private long lastSnapFrameMs = 0L;
    private boolean snapping = false;

    private final Runnable statusTicker = new Runnable() {
        @Override public void run() {
            if (orbView != null) {
                orbView.setStatus(OrbStatusReader.read(OrbOverlayService.this));
            }
            handler.postDelayed(this, 15_000L);
        }
    };

    private final Runnable snapTick = new Runnable() {
        @Override public void run() {
            if (!snapping || orbView == null || orbParams == null) return;
            long now = SystemClock.uptimeMillis();
            float dt = Math.max(0.001f, Math.min(0.032f, (now - lastSnapFrameMs) / 1000f));
            lastSnapFrameMs = now;
            snapping = snapSpringX.step(dt, 0.5f, 4f);
            orbParams.x = Math.round(snapSpringX.value);
            updateOrbLayoutSafe();
            if (snapping) handler.postDelayed(this, 12L);
        }
    };

    public static boolean isRunning() {
        return running;
    }

    public static void startSafe(Context ctx) {
        if (ctx == null || !LauncherConfig.isOrbEnabled(ctx)) return;
        if (!Settings.canDrawOverlays(ctx) && FloatingBallAccessibilityService.getOverlayWindowManager() == null) return;
        dispatchActionSafe(ctx, null);
    }

    public static void reattachOrStartSafe(Context ctx) {
        if (ctx == null || !LauncherConfig.isOrbEnabled(ctx)) return;
        if (!Settings.canDrawOverlays(ctx) && FloatingBallAccessibilityService.getOverlayWindowManager() == null) return;
        dispatchActionSafe(ctx, ACTION_REATTACH);
    }

    private static void dispatchActionSafe(Context ctx, String action) {
        try {
            Intent intent = new Intent(ctx, OrbOverlayService.class);
            if (action != null) intent.setAction(action);
            ctx.startForegroundService(intent);
        } catch (Throwable ignored) {
            try {
                Intent intent = new Intent(ctx, OrbOverlayService.class);
                if (action != null) intent.setAction(action);
                ctx.startService(intent);
            } catch (Throwable ignored2) {}
        }
    }

    public static void stopSafe(Context ctx) {
        if (ctx == null) return;
        try { ctx.stopService(new Intent(ctx, OrbOverlayService.class)); }
        catch (Throwable ignored) {}
    }

    @Override public void onCreate() {
        super.onCreate();
        running = true;
        windowHost = new OverlayWindowHost(this);
        startForegroundNotification();
        RecentAppsTracker.get().seedFromUsageIfNeeded(this, false);
        WeatherClient.refreshAsync(this, WeatherClient.cached(this), false, null);
        if (windowHost.canShowOverlay()) {
            attachOrb();
        } else {
            stopSelf();
        }
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (windowHost == null) windowHost = new OverlayWindowHost(this);
        String action = intent != null ? intent.getAction() : null;
        if (ACTION_STOP.equals(action) || !LauncherConfig.isOrbEnabled(this) || !windowHost.canShowOverlay()) {
            stopSelf();
            return START_NOT_STICKY;
        }
        if (ACTION_REATTACH.equals(action) && windowHost.refreshBinding()) {
            detachAllOverlays();
            attachOrb();
        } else if (orbView == null) {
            attachOrb();
        }
        if (ACTION_OPEN_FAN.equals(action)) {
            openRadialFan(false);
        } else if (ACTION_OPEN_PANEL.equals(action)) {
            openControlPanel();
        } else if (ACTION_REFRESH.equals(action) && orbView != null) {
            orbView.setStatus(OrbStatusReader.read(this));
        }
        return START_STICKY;
    }

    @Override public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        dismissFan();
        dismissPanel();
        if (orbView != null && orbParams != null) {
            placeOrbAtSavedEdge();
        }
    }

    @Override public void onDestroy() {
        running = false;
        snapping = false;
        handler.removeCallbacksAndMessages(null);
        detachAllOverlays();
        super.onDestroy();
    }

    private void detachAllOverlays() {
        dismissPanel();
        dismissFan();
        if (orbView != null) {
            windowHost.removeView(orbView);
            orbView = null;
        }
    }

    @Override public IBinder onBind(Intent intent) {
        return null;
    }

    // ------------------------------------------------------------------------
    // Orb Attachment & Positioning
    // ------------------------------------------------------------------------

    private void attachOrb() {
        if (windowHost == null || orbView != null) return;
        windowHost.refreshBinding();
        leftEdge = LauncherConfig.isOrbLeftEdge(this);
        tucked = LauncherConfig.isOrbTucked(this);
        orbView = new OrbView(this, this);
        orbView.setEdgeState(leftEdge, tucked);

        orbParams = windowHost.createParams(
            orbView.desiredWidthPx(),
            orbView.desiredHeightPx(),
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL
                | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
        );
        placeOrbAtSavedEdge();

        if (!windowHost.addView(orbView, orbParams)) {
            orbView = null;
            return;
        }
        handler.removeCallbacks(statusTicker);
        handler.post(statusTicker);
    }

    private void placeOrbAtSavedEdge() {
        if (orbView == null || orbParams == null) return;
        Rect bounds = windowHost.screenBounds();
        int[] safeV = windowHost.safeVerticalInsets();
        float dp = Math.max(1f, getResources().getDisplayMetrics().density);
        int w = orbView.desiredWidthPx();
        int h = orbView.desiredHeightPx();
        int edgePad = tucked ? 0 : Math.round(FbSpecGen.EDGE_MARGIN_DP * dp);
        orbParams.width = w;
        orbParams.height = h;
        orbParams.x = leftEdge ? edgePad : Math.max(0, bounds.width() - w - edgePad);
        int minY = safeV[0] + Math.round(12f * dp);
        int maxY = Math.max(minY, bounds.height() - safeV[1] - h - Math.round(12f * dp));
        int targetY = Math.round(bounds.height() * LauncherConfig.getOrbYFraction(this) - h * 0.5f);
        orbParams.y = Math.max(minY, Math.min(maxY, targetY));
        if (orbView.isAttachedToWindow()) updateOrbLayoutSafe();
    }

    private void updateOrbLayoutSafe() {
        if (windowHost != null) windowHost.updateView(orbView, orbParams);
    }

    // ------------------------------------------------------------------------
    // OrbView.Listener
    // ------------------------------------------------------------------------

    @Override public void onTap() {
        if (panelOverlay != null) {
            dismissPanel();
            return;
        }
        if (fanOverlay != null) {
            dismissFan();
        } else {
            openRadialFan(false);
        }
    }

    @Override public void onFlickStart(float rawX, float rawY) {
        dismissPanel();
        openRadialFan(true);
    }

    @Override public void onFlickMove(float rawX, float rawY) {
        if (fanOverlay != null) fanOverlay.updateFlickPointer(rawX, rawY);
    }

    @Override public void onFlickEnd(float rawX, float rawY, boolean canceled) {
        if (fanOverlay != null) {
            fanOverlay.commitFlick(rawX, rawY, canceled);
        }
    }

    @Override public void onDragStart(float rawX, float rawY) {
        dismissFan();
        dismissPanel();
        snapping = false;
        handler.removeCallbacks(snapTick);
        if (tucked) setTucked(false);
        if (orbParams != null) {
            dragOffsetX = rawX - orbParams.x;
            dragOffsetY = rawY - orbParams.y;
        }
    }

    @Override public void onDragMove(float rawX, float rawY) {
        if (orbParams == null) return;
        Rect bounds = windowHost.screenBounds();
        int[] safeV = windowHost.safeVerticalInsets();
        int minY = safeV[0];
        int maxY = Math.max(minY, bounds.height() - safeV[1] - orbParams.height);
        orbParams.x = Math.max(0, Math.min(bounds.width() - orbParams.width, Math.round(rawX - dragOffsetX)));
        orbParams.y = Math.max(minY, Math.min(maxY, Math.round(rawY - dragOffsetY)));
        updateOrbLayoutSafe();
    }

    @Override public void onDragEnd(float rawX, float rawY) {
        if (orbParams == null || orbView == null) return;
        Rect bounds = windowHost.screenBounds();
        float dp = Math.max(1f, getResources().getDisplayMetrics().density);
        float centerX = orbParams.x + orbParams.width * 0.5f;
        leftEdge = centerX < bounds.width() * 0.5f;
        int edgePad = tucked ? 0 : Math.round(FbSpecGen.EDGE_MARGIN_DP * dp);
        int targetX = leftEdge ? edgePad : Math.max(0, bounds.width() - orbParams.width - edgePad);

        LauncherConfig.setOrbLeftEdge(this, leftEdge);
        float yFrac = (orbParams.y + orbParams.height * 0.5f) / Math.max(1f, bounds.height());
        LauncherConfig.setOrbYFraction(this, yFrac);
        orbView.setEdgeState(leftEdge, tucked);

        snapSpringX.snap(orbParams.x);
        snapSpringX.target = targetX;
        lastSnapFrameMs = SystemClock.uptimeMillis();
        snapping = true;
        handler.removeCallbacks(snapTick);
        handler.post(snapTick);
    }

    @Override public void onTuckRequested(boolean tuck) {
        setTucked(tuck);
    }

    private void setTucked(boolean nextTuck) {
        tucked = nextTuck;
        LauncherConfig.setOrbTucked(this, tucked);
        if (orbView != null) {
            orbView.setEdgeState(leftEdge, tucked);
            placeOrbAtSavedEdge();
        }
    }

    // ------------------------------------------------------------------------
    // Radial Fan & Control Panel Overlays
    // ------------------------------------------------------------------------

    private void openRadialFan(boolean flickMode) {
        dismissFan();
        dismissPanel();
        if (windowHost == null || orbView == null || orbParams == null) return;

        Rect bounds = windowHost.screenBounds();
        int[] safeV = windowHost.safeVerticalInsets();
        float anchorX = orbParams.x + orbParams.width * 0.5f;
        float anchorY = orbParams.y + orbParams.height * 0.5f;
        List<RecentAppsTracker.AppEntry> recent = RecentAppsTracker.get()
            .getRecentEntries(this, RadialFanLayout.MAX_OUTER_APPS);

        fanOverlay = new RadialFanOverlay(this, this);
        fanOverlay.configure(
            anchorX, anchorY, bounds.width(), bounds.height(),
            safeV[0], safeV[1], leftEdge, recent, flickMode
        );

        int flags = 0;
        if (flickMode) {
            flags |= WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        }
        WindowManager.LayoutParams lp = windowHost.createFullscreenParams(flags);
        if (windowHost.addView(fanOverlay, lp)) {
            orbView.setFanOpen(true);
        } else {
            fanOverlay = null;
        }
    }

    private void dismissFan() {
        if (fanOverlay != null) {
            windowHost.removeView(fanOverlay);
            fanOverlay = null;
        }
        if (orbView != null) orbView.setFanOpen(false);
    }

    private void openControlPanel() {
        dismissFan();
        dismissPanel();
        if (windowHost == null) return;

        panelOverlay = new ControlPanelOverlay(this, this, tucked);
        WindowManager.LayoutParams lp = windowHost.createFullscreenParams(0);
        if (!windowHost.addView(panelOverlay, lp)) {
            panelOverlay.cleanup();
            panelOverlay = null;
        }
    }

    private void dismissPanel() {
        if (panelOverlay != null) {
            panelOverlay.cleanup();
            windowHost.removeView(panelOverlay);
            panelOverlay = null;
        }
    }

    // ------------------------------------------------------------------------
    // Actions (RadialFanOverlay.Listener + ControlPanelOverlay.Listener)
    // ------------------------------------------------------------------------

    @Override public void onActionTriggered(String actionId) {
        dismissFan();
        switch (actionId) {
            case OrbIconPainter.ICON_LAUNCHER:
                openLauncher();
                break;
            case OrbIconPainter.ICON_CONTROL:
                openControlPanel();
                break;
            case OrbIconPainter.ICON_SCREENSHOT:
                onTakeScreenshot();
                break;
            case OrbIconPainter.ICON_LAST_APP:
                switchToLastApp();
                break;
            case OrbIconPainter.ICON_NOTIFICATIONS:
                onOpenNotifications();
                break;
            case OrbIconPainter.ICON_BACK:
                onGoBack();
                break;
            default:
                break;
        }
    }

    @Override public void onAppSelected(String packageName) {
        dismissFan();
        dismissPanel();
        if (!RecentAppsTracker.get().switchToPackage(this, packageName)) {
            Toast.makeText(this, "无法切换到该应用", Toast.LENGTH_SHORT).show();
        }
    }

    @Override public void onDismissRequested() {
        dismissFan();
        dismissPanel();
    }

    private void openLauncher() {
        dismissFan();
        dismissPanel();
        Intent home = new Intent(this, LauncherHomeActivity.class);
        home.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        startActivity(home);
    }

    @Override public void onOpenSettings() {
        dismissFan();
        dismissPanel();
        Intent settings = new Intent(this, SettingsActivity.class);
        settings.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        startActivity(settings);
    }

    @Override public void onToggleTuck() {
        dismissPanel();
        setTucked(!tucked);
    }

    @Override public void onTakeScreenshot() {
        dismissFan();
        dismissPanel();
        if (!FloatingBallAccessibilityService.isConnected()) {
            promptEnableAccessibility();
            return;
        }
        // Hide the orb briefly so SurfaceFlinger captures a spotless screenshot with zero orb photobomb.
        if (orbView != null) orbView.setVisibility(View.INVISIBLE);
        handler.postDelayed(() -> {
            boolean ok = FloatingBallAccessibilityService.takeScreenshot();
            handler.postDelayed(() -> {
                if (orbView != null) orbView.setVisibility(View.VISIBLE);
                if (!ok) Toast.makeText(this, "截屏调用失败", Toast.LENGTH_SHORT).show();
            }, 620L);
        }, 220L);
    }

    @Override public void onOpenNotifications() {
        dismissPanel();
        runAccessibilityAction(FloatingBallAccessibilityService::openNotifications);
    }

    @Override public void onOpenQuickSettings() {
        dismissPanel();
        runAccessibilityAction(FloatingBallAccessibilityService::openQuickSettings);
    }

    @Override public void onOpenRecents() {
        dismissPanel();
        runAccessibilityAction(FloatingBallAccessibilityService::openRecents);
    }

    @Override public void onGoBack() {
        dismissPanel();
        runAccessibilityAction(FloatingBallAccessibilityService::goBack);
    }

    @Override public void onLockScreen() {
        dismissPanel();
        runAccessibilityAction(FloatingBallAccessibilityService::lockScreen);
    }

    @Override public void onOpenWifiPanel() {
        dismissPanel();
        Intent panel = new Intent(Settings.Panel.ACTION_INTERNET_CONNECTIVITY);
        panel.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try { startActivity(panel); }
        catch (Throwable ignored) {
            Intent fallback = new Intent(Settings.ACTION_WIFI_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            try { startActivity(fallback); } catch (Throwable ignored2) {}
        }
    }

    @Override public void onOpenBluetoothSettings() {
        dismissPanel();
        Intent bt = new Intent(Settings.ACTION_BLUETOOTH_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try { startActivity(bt); } catch (Throwable ignored) {}
    }

    @Override public void onRequestWriteSettings() {
        dismissPanel();
        Toast.makeText(this, "请授权修改系统设置以调节亮度与旋转", Toast.LENGTH_SHORT).show();
        Intent i = new Intent(Settings.ACTION_MANAGE_WRITE_SETTINGS, Uri.parse("package:" + getPackageName()));
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try { startActivity(i); } catch (Throwable ignored) {}
    }

    private void switchToLastApp() {
        String lastPkg = RecentAppsTracker.get().getLastAppPackage(this);
        if (lastPkg == null || !RecentAppsTracker.get().switchToPackage(this, lastPkg)) {
            Toast.makeText(this, "暂无可切换的上一应用", Toast.LENGTH_SHORT).show();
        }
    }

    private interface BooleanAction {
        boolean run();
    }

    private void runAccessibilityAction(BooleanAction action) {
        if (!FloatingBallAccessibilityService.isConnected()) {
            promptEnableAccessibility();
            return;
        }
        action.run();
    }

    private void promptEnableAccessibility() {
        Toast.makeText(this, "请在无障碍设置中开启 FloatingBall", Toast.LENGTH_LONG).show();
        Intent i = new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try { startActivity(i); } catch (Throwable ignored) {}
    }

    // ------------------------------------------------------------------------
    // Foreground Notification
    // ------------------------------------------------------------------------

    private void startForegroundNotification() {
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (nm != null) {
            NotificationChannel ch = new NotificationChannel(
                CHANNEL_ID, "FloatingBall 悬浮球服务", NotificationManager.IMPORTANCE_MIN
            );
            ch.setShowBadge(false);
            nm.createNotificationChannel(ch);
        }
        PendingIntent openSettings = PendingIntent.getActivity(
            this, 1,
            new Intent(this, SettingsActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
        );
        int iconRes = getApplicationInfo().icon != 0
            ? getApplicationInfo().icon
            : android.R.drawable.ic_menu_compass;
        Notification notif = new Notification.Builder(this, CHANNEL_ID)
            .setSmallIcon(iconRes)
            .setContentTitle("FloatingBall 悬浮球运行中")
            .setContentText("点击进入设置 · 长按球体可拖动位置")
            .setOngoing(true)
            .setContentIntent(openSettings)
            .build();
        if (Build.VERSION.SDK_INT >= 34) {
            startForeground(NOTIF_ID, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        } else {
            startForeground(NOTIF_ID, notif);
        }
    }
}
