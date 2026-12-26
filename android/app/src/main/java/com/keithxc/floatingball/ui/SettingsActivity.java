package com.keithxc.floatingball.ui;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ResolveInfo;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;
import com.keithxc.floatingball.core.LauncherConfig;
import com.keithxc.floatingball.home.LauncherHomeActivity;
import com.keithxc.floatingball.home.UsageStatsReader;
import com.keithxc.floatingball.orb.FloatingBallAccessibilityService;
import com.keithxc.floatingball.orb.OrbOverlayService;

/** Clean standalone settings dashboard for FloatingBall Android (Orb + Launcher). */
public final class SettingsActivity extends Activity {
    private static final int BG_DARK = 0xFF000000;
    private static final int CARD_BG = 0xFF12151C;
    private static final int BORDER = 0xFF232936;
    private static final int TEXT_PRIMARY = 0xFFF1F5F9;
    private static final int TEXT_MUTED = 0xFF8B96A8;
    private static final int TEAL = 0xFF5EEAD4;
    private static final int SKY = 0xFF38BDF8;

    private TextView statusBadge;
    private TextView orbDetail;
    private TextView launcherDetail;
    private Switch orbSwitch;
    private Switch hideStatusBarSwitch;
    private Switch hapticSwitch;
    private boolean updatingSwitches = false;

    @Override protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().setStatusBarColor(BG_DARK);
        getWindow().setNavigationBarColor(BG_DARK);
        setContentView(buildUi());
    }

    @Override protected void onResume() {
        super.onResume();
        if (LauncherConfig.isOrbEnabled(this) && Settings.canDrawOverlays(this)) {
            OrbOverlayService.startSafe(this);
        }
        refreshStatus();
    }

    private View buildUi() {
        float dp = Math.max(1f, getResources().getDisplayMetrics().density);
        int padH = Math.round(16f * dp);

        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(BG_DARK);
        scroll.setFillViewport(true);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(padH, Math.round(44f * dp), padH, Math.round(32f * dp));
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            int top = insets.getInsetsIgnoringVisibility(WindowInsets.Type.statusBars()).top;
            int bottom = insets.getInsetsIgnoringVisibility(WindowInsets.Type.navigationBars()).bottom;
            v.setPadding(padH, Math.max(top + Math.round(16f * dp), Math.round(44f * dp)), padH, bottom + Math.round(24f * dp));
            return insets;
        });
        scroll.addView(root);

        TextView title = new TextView(this);
        title.setText("FLOATINGBALL ANDROID  v" + LauncherConfig.VERSION);
        title.setTextColor(TEXT_PRIMARY);
        title.setTextSize(19f);
        title.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        root.addView(title);

        statusBadge = new TextView(this);
        statusBadge.setTextColor(TEAL);
        statusBadge.setTextSize(12.5f);
        statusBadge.setTypeface(Typeface.MONOSPACE, Typeface.NORMAL);
        statusBadge.setPadding(0, Math.round(6f * dp), 0, Math.round(14f * dp));
        root.addView(statusBadge);

        LinearLayout orbCard = makeCard(root, "FLOATING ORB · 悬浮球与控制面板", dp);
        orbSwitch = new Switch(this);
        orbSwitch.setText("启用全局悬浮球（重启自动恢复）");
        orbSwitch.setTextColor(TEXT_PRIMARY);
        orbSwitch.setTextSize(14f);
        orbSwitch.setPadding(0, Math.round(2f * dp), 0, Math.round(8f * dp));
        orbSwitch.setOnCheckedChangeListener((b, checked) -> {
            if (updatingSwitches) return;
            applyTint(orbSwitch, checked);
            LauncherConfig.setOrbEnabled(this, checked);
            if (checked) {
                if (!Settings.canDrawOverlays(this)) {
                    Toast.makeText(this, "请先授权悬浮窗权限", Toast.LENGTH_SHORT).show();
                    launchSafely(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:" + getPackageName())));
                } else {
                    OrbOverlayService.startSafe(this);
                }
            } else {
                OrbOverlayService.stopSafe(this);
            }
            refreshStatus();
        });
        orbCard.addView(orbSwitch);

        orbDetail = new TextView(this);
        orbDetail.setTextColor(TEXT_MUTED);
        orbDetail.setTextSize(12.2f);
        orbDetail.setLineSpacing(Math.round(4f * dp), 1f);
        orbDetail.setPadding(0, 0, 0, Math.round(10f * dp));
        orbCard.addView(orbDetail);

        LinearLayout orbRow1 = makeRow(orbCard, dp);
        addButton(orbRow1, "悬浮窗权限", TEAL, dp, v ->
            launchSafely(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:" + getPackageName()))));
        addButton(orbRow1, "无障碍（截屏/切应用）", SKY, dp, v ->
            launchSafely(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));

        LinearLayout orbRow2 = makeRow(orbCard, dp);
        addButton(orbRow2, "亮度/旋转权限", SKY, dp, v ->
            launchSafely(new Intent(Settings.ACTION_MANAGE_WRITE_SETTINGS, Uri.parse("package:" + getPackageName()))));
        addButton(orbRow2, "打开控制面板", TEAL, dp, v -> triggerOrbAction(OrbOverlayService.ACTION_OPEN_PANEL));

        LinearLayout launcherCard = makeCard(root, "LAUNCHER & USAGE · 桌面与使用记录", dp);
        hideStatusBarSwitch = new Switch(this);
        hideStatusBarSwitch.setText("隐藏桌面顶部状态栏（顶部下滑可临时呼出）");
        hideStatusBarSwitch.setTextColor(TEXT_PRIMARY);
        hideStatusBarSwitch.setTextSize(14f);
        hideStatusBarSwitch.setPadding(0, Math.round(2f * dp), 0, Math.round(8f * dp));
        hideStatusBarSwitch.setOnCheckedChangeListener((b, checked) -> {
            if (updatingSwitches) return;
            applyTint(hideStatusBarSwitch, checked);
            LauncherConfig.setHideLauncherStatusBar(this, checked);
        });
        launcherCard.addView(hideStatusBarSwitch);

        launcherDetail = new TextView(this);
        launcherDetail.setTextColor(TEXT_MUTED);
        launcherDetail.setTextSize(12.2f);
        launcherDetail.setLineSpacing(Math.round(4f * dp), 1f);
        launcherDetail.setPadding(0, 0, 0, Math.round(10f * dp));
        launcherCard.addView(launcherDetail);

        LinearLayout row1 = makeRow(launcherCard, dp);
        addButton(row1, "打开启动器", TEAL, dp, v -> startActivity(new Intent(this, LauncherHomeActivity.class)));
        addButton(row1, "设为默认桌面", SKY, dp, v -> launchSafely(new Intent(Settings.ACTION_HOME_SETTINGS)));

        LinearLayout row2 = makeRow(launcherCard, dp);
        addButton(row2, "使用记录权限", SKY, dp, v -> launchSafely(new Intent(Settings.ACTION_USAGE_ACCESS_SETTINGS)));
        addButton(row2, "重置常用记录", BORDER, dp, v -> {
            LauncherConfig.prefs(this).edit()
                .remove("launcher_launch_counts")
                .remove("launcher_suppressed_defaults")
                .apply();
            Toast.makeText(this, "已重置常用记录", Toast.LENGTH_SHORT).show();
        });

        LinearLayout prefCard = makeCard(root, "INTERACTION · 手势与反馈", dp);
        hapticSwitch = new Switch(this);
        hapticSwitch.setText("线性马达震动反馈（轮盘 / 波浪索引）");
        hapticSwitch.setTextColor(TEXT_PRIMARY);
        hapticSwitch.setTextSize(14f);
        hapticSwitch.setPadding(0, Math.round(4f * dp), 0, Math.round(6f * dp));
        hapticSwitch.setOnCheckedChangeListener((b, checked) -> {
            if (updatingSwitches) return;
            applyTint(hapticSwitch, checked);
            LauncherConfig.setHapticsEnabled(this, checked);
        });
        prefCard.addView(hapticSwitch);

        TextView guide = new TextView(this);
        guide.setText("• 轻点悬浮球：展开双环轮盘（内环 5 功能 + 外环最近软件速切）\n"
            + "• 按住向内滑：一笔滑动直达截屏 / 控制面板 / 切换软件\n"
            + "• 停住长按 0.4s：自由拖动并自动吸附左右侧边\n"
            + "• 向屏幕外边缘推：收起为窄边时间胶囊");
        guide.setTextColor(TEXT_MUTED);
        guide.setTextSize(12.2f);
        guide.setLineSpacing(Math.round(4.5f * dp), 1f);
        guide.setPadding(0, Math.round(6f * dp), 0, 0);
        prefCard.addView(guide);

        return scroll;
    }

    private void triggerOrbAction(String action) {
        if (!Settings.canDrawOverlays(this)) {
            Toast.makeText(this, "请先授权悬浮窗权限", Toast.LENGTH_SHORT).show();
            return;
        }
        LauncherConfig.setOrbEnabled(this, true);
        Intent i = new Intent(this, OrbOverlayService.class).setAction(action);
        try { startForegroundService(i); }
        catch (Throwable ignored) {
            try { startService(i); } catch (Throwable ignored2) {}
        }
    }

    private void refreshStatus() {
        boolean isHome = isDefaultHome();
        boolean hasOverlay = Settings.canDrawOverlays(this);
        boolean hasA11y = FloatingBallAccessibilityService.isEnabledInSettings(this);
        boolean a11yLive = FloatingBallAccessibilityService.isConnected();
        boolean hasWrite = Settings.System.canWrite(this);
        boolean hasUsage = UsageStatsReader.hasPermission(this);
        boolean orbOn = LauncherConfig.isOrbEnabled(this);
        boolean hideStatusBar = LauncherConfig.isHideLauncherStatusBar(this);
        boolean haptics = LauncherConfig.isHapticsEnabled(this);

        updatingSwitches = true;
        orbSwitch.setChecked(orbOn);
        applyTint(orbSwitch, orbOn);
        hideStatusBarSwitch.setChecked(hideStatusBar);
        applyTint(hideStatusBarSwitch, hideStatusBar);
        hapticSwitch.setChecked(haptics);
        applyTint(hapticSwitch, haptics);
        updatingSwitches = false;

        boolean ready = hasOverlay && a11yLive && OrbOverlayService.isRunning();
        statusBadge.setText(ready
            ? "● 悬浮球与启动器已就绪 · 零 ADB 重启持久"
            : "○ 悬浮球待补全权限 · 下方可一键开启");
        statusBadge.setTextColor(ready ? TEAL : SKY);

        orbDetail.setText("悬浮球服务：" + (OrbOverlayService.isRunning() ? "运行中 ✓" : "未启动")
            + "\n悬浮窗权限：" + (hasOverlay ? "已授权 ✓" : "未授权")
            + "\n无障碍助手（截屏 / 最近应用 / 锁屏 / 返回）：" + (a11yLive ? "已连接 ✓" : (hasA11y ? "已启用" : "未开启"))
            + "\n修改系统设置（亮度 / 自动旋转）：" + (hasWrite ? "已授权 ✓" : "未授权"));

        launcherDetail.setText("默认桌面：" + (isHome ? "FloatingBall ✓" : "其他桌面")
            + "\n使用记录权限（真实常用 + 热力底色）：" + (hasUsage ? "已授权 ✓" : "未授权"));
    }

    private boolean isDefaultHome() {
        Intent i = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME);
        ResolveInfo ri = getPackageManager().resolveActivity(i, 0);
        return ri != null && ri.activityInfo != null && getPackageName().equals(ri.activityInfo.packageName);
    }

    private void launchSafely(Intent intent) {
        try { startActivity(intent); }
        catch (ActivityNotFoundException e) { Toast.makeText(this, "无法打开系统设置页", Toast.LENGTH_SHORT).show(); }
    }

    private LinearLayout makeCard(LinearLayout parent, String header, float dp) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        int p = Math.round(14f * dp);
        card.setPadding(p, p, p, p);
        card.setBackground(rounded(CARD_BG, BORDER, 14f * dp, dp));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = Math.round(12f * dp);
        parent.addView(card, lp);

        TextView h = new TextView(this);
        h.setText(header);
        h.setTextColor(TEAL);
        h.setTextSize(11f);
        h.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        h.setPadding(0, 0, 0, Math.round(8f * dp));
        card.addView(h);
        return card;
    }

    private LinearLayout makeRow(LinearLayout parent, float dp) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = Math.round(8f * dp);
        parent.addView(row, lp);
        return row;
    }

    private void addButton(LinearLayout row, String label, int stroke, float dp, View.OnClickListener click) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(TEXT_PRIMARY);
        b.setTextSize(12f);
        b.setBackground(rounded(0xFF1A202C, stroke, 10f * dp, dp));
        b.setOnClickListener(click);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        lp.rightMargin = Math.round(8f * dp);
        row.addView(b, lp);
    }

    private static void applyTint(Switch sw, boolean checked) {
        sw.setThumbTintList(ColorStateList.valueOf(checked ? TEAL : 0xFF94A3B8));
        sw.setTrackTintList(ColorStateList.valueOf(checked ? 0xFF164E3E : 0xFF334155));
    }

    private static GradientDrawable rounded(int fill, int stroke, float radius, float dp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(radius);
        d.setStroke(Math.max(1, Math.round(dp)), stroke);
        return d;
    }
}
