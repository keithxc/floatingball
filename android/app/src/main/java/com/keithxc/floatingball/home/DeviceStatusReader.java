package com.keithxc.floatingball.home;

import android.app.ActivityManager;
import android.app.AlarmManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Environment;
import android.os.StatFs;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Reads compact local device telemetry (battery, charging, battery temp, RAM, free storage,
 * next alarm) with zero extra runtime permissions.
 */
public final class DeviceStatusReader {
    private DeviceStatusReader() {}

    public static String buildTelemetryLine(Context ctx, WeatherClient.Snapshot weather) {
        StringBuilder sb = new StringBuilder();
        if (weather != null) {
            String detail = weather.detailText();
            if (!detail.isEmpty()) sb.append(detail);
        }
        String bat = readBattery(ctx);
        if (!bat.isEmpty()) appendSegment(sb, bat);
        String ram = readRam(ctx);
        if (!ram.isEmpty()) appendSegment(sb, ram);
        String storage = readFreeStorage();
        if (!storage.isEmpty()) appendSegment(sb, storage);
        String alarm = readNextAlarm(ctx);
        if (!alarm.isEmpty()) appendSegment(sb, alarm);
        return sb.toString();
    }

    private static void appendSegment(StringBuilder sb, String part) {
        if (sb.length() > 0) sb.append(" · ");
        sb.append(part);
    }

    private static String readBattery(Context ctx) {
        try {
            Intent intent = ctx.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if (intent == null) return "";
            int level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
            int scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
            int status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
            int tempTenths = intent.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1);
            int pct = (level >= 0 && scale > 0) ? Math.round(level * 100f / scale) : -1;
            boolean charging = status == BatteryManager.BATTERY_STATUS_CHARGING
                || status == BatteryManager.BATTERY_STATUS_FULL;
            StringBuilder sb = new StringBuilder();
            if (pct >= 0) sb.append(charging ? "⚡" : "🔋").append(pct).append('%');
            if (tempTenths > 0) {
                if (sb.length() > 0) sb.append(' ');
                sb.append(String.format(Locale.US, "%.1f°C", tempTenths / 10.0));
            }
            return sb.toString();
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static String readRam(Context ctx) {
        try {
            ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
            if (am == null) return "";
            ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
            am.getMemoryInfo(mi);
            if (mi.totalMem <= 0L) return "";
            double usedGb = (mi.totalMem - mi.availMem) / (1024.0 * 1024.0 * 1024.0);
            double totalGb = mi.totalMem / (1024.0 * 1024.0 * 1024.0);
            return String.format(Locale.US, "RAM %.1f/%.0fG", usedGb, totalGb);
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static String readFreeStorage() {
        try {
            StatFs stat = new StatFs(Environment.getDataDirectory().getPath());
            long availGb = stat.getAvailableBytes() / (1024L * 1024L * 1024L);
            return "余" + availGb + "G";
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static String readNextAlarm(Context ctx) {
        try {
            AlarmManager am = (AlarmManager) ctx.getSystemService(Context.ALARM_SERVICE);
            if (am == null) return "";
            AlarmManager.AlarmClockInfo info = am.getNextAlarmClock();
            if (info == null || info.getTriggerTime() <= 0L) return "";
            return "⏰" + new SimpleDateFormat("HH:mm", Locale.US).format(new Date(info.getTriggerTime()));
        } catch (Throwable ignored) {
            return "";
        }
    }
}
