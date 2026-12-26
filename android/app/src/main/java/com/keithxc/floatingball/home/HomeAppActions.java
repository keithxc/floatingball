package com.keithxc.floatingball.home;

import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.pm.LauncherApps;
import android.net.Uri;
import android.os.Process;
import android.provider.Settings;
import android.view.View;
import android.widget.EditText;
import android.widget.PopupMenu;
import android.widget.Toast;
import com.keithxc.floatingball.home.AppIndex.AppItem;

/**
 * Encapsulates launcher app launching, Google fallback search, and long-press management actions.
 */
final class HomeAppActions {
    private HomeAppActions() {}

    static void showMenu(
        Context ctx, View anchor, AppItem item, boolean inFrequent, Runnable onRemoveFrequent
    ) {
        PopupMenu menu = new PopupMenu(ctx, anchor);
        if (inFrequent) menu.getMenu().add(0, 1, 0, "移出常用");
        menu.getMenu().add(0, 2, 1, "应用信息");
        menu.getMenu().add(0, 3, 2, "卸载应用");
        menu.setOnMenuItemClickListener(mi -> {
            if (mi.getItemId() == 1) {
                onRemoveFrequent.run();
                return true;
            }
            if (mi.getItemId() == 2) {
                openAppInfo(ctx, item.packageName);
                return true;
            }
            if (mi.getItemId() == 3) {
                requestUninstall(ctx, item.packageName);
                return true;
            }
            return false;
        });
        menu.show();
    }

    static boolean launch(Context ctx, LauncherApps launcherApps, AppItem item) {
        try {
            if (launcherApps != null && item.component != null) {
                launcherApps.startMainActivity(item.component, Process.myUserHandle(), null, null);
            } else {
                Intent launch = new Intent(Intent.ACTION_MAIN);
                launch.addCategory(Intent.CATEGORY_LAUNCHER);
                launch.setComponent(item.component);
                launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
                ctx.startActivity(launch);
            }
            return true;
        } catch (Throwable unavailable) {
            Toast.makeText(ctx, "无法打开 " + item.label, Toast.LENGTH_SHORT).show();
            return false;
        }
    }

    static boolean webSearch(Context ctx, String query) {
        try {
            Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse("https://www.google.com/search?q=" + Uri.encode(query)));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
            return true;
        } catch (Throwable unavailable) {
            Toast.makeText(ctx, "无法打开浏览器", Toast.LENGTH_SHORT).show();
            return false;
        }
    }

    private static void openAppInfo(Context ctx, String pkg) {
        try {
            Intent i = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + pkg));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
        } catch (Throwable ignored) {}
    }

    private static void requestUninstall(Context ctx, String pkg) {
        try {
            Intent i = new Intent(Intent.ACTION_DELETE, Uri.parse("package:" + pkg));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
        } catch (Throwable ignored) {}
    }

    static void showWeatherCityDialog(Context ctx, Runnable onRefresh) {
        EditText input = new EditText(ctx);
        input.setSingleLine(true);
        input.setHint("城市名（如 上海 / 北京 / Tokyo，留空自动）");
        input.setText(WeatherClient.customCity(ctx));
        int pad = Math.round(18f * Math.max(1f, ctx.getResources().getDisplayMetrics().density));
        android.widget.FrameLayout wrap = new android.widget.FrameLayout(ctx);
        wrap.setPadding(pad, pad / 2, pad, 0);
        wrap.addView(input);

        new AlertDialog.Builder(ctx, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("天气城市")
            .setView(wrap)
            .setPositiveButton("确定", (d, w) -> {
                WeatherClient.setCustomCity(ctx, input.getText().toString());
                onRefresh.run();
            })
            .setNeutralButton("自动定位", (d, w) -> {
                WeatherClient.setCustomCity(ctx, "");
                onRefresh.run();
            })
            .setNegativeButton("取消", null)
            .show();
    }
}
