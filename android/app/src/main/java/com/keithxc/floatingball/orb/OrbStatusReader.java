package com.keithxc.floatingball.orb;

import android.app.ActivityManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioManager;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.BatteryManager;
import android.provider.Settings;

/** Fast system status snapshot powering the status orb arcs and floating control panel. */
public final class OrbStatusReader {
    public static final class Snapshot {
        public final int batteryPct;
        public final boolean charging;
        public final int brightnessPct;
        public final int volumePct;
        public final boolean volumeMuted;
        public final int ramPct;
        public final boolean networkConnected;
        public final boolean wifiConnected;
        public final boolean autoRotate;

        public Snapshot(
            int batteryPct, boolean charging, int brightnessPct, int volumePct,
            boolean volumeMuted, int ramPct, boolean networkConnected,
            boolean wifiConnected, boolean autoRotate
        ) {
            this.batteryPct = batteryPct;
            this.charging = charging;
            this.brightnessPct = brightnessPct;
            this.volumePct = volumePct;
            this.volumeMuted = volumeMuted;
            this.ramPct = ramPct;
            this.networkConnected = networkConnected;
            this.wifiConnected = wifiConnected;
            this.autoRotate = autoRotate;
        }
    }

    private OrbStatusReader() {}

    public static Snapshot read(Context ctx) {
        int batPct = 100;
        boolean charging = false;
        try {
            Intent bi = ctx.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if (bi != null) {
                int level = bi.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
                int scale = bi.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
                int status = bi.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
                if (level >= 0 && scale > 0) batPct = clampPct(Math.round(level * 100f / scale));
                charging = status == BatteryManager.BATTERY_STATUS_CHARGING
                    || status == BatteryManager.BATTERY_STATUS_FULL;
            }
        } catch (Throwable ignored) {}

        int brightPct = readBrightnessPct(ctx);

        int volPct = 50;
        boolean muted = false;
        try {
            AudioManager am = (AudioManager) ctx.getSystemService(Context.AUDIO_SERVICE);
            if (am != null) {
                int cur = am.getStreamVolume(AudioManager.STREAM_MUSIC);
                int max = Math.max(1, am.getStreamMaxVolume(AudioManager.STREAM_MUSIC));
                volPct = clampPct(Math.round(cur * 100f / max));
                muted = cur == 0 || am.isStreamMute(AudioManager.STREAM_MUSIC);
            }
        } catch (Throwable ignored) {}

        int ramPct = 0;
        try {
            ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
            if (am != null) {
                ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
                am.getMemoryInfo(mi);
                if (mi.totalMem > 0L) {
                    ramPct = clampPct((int) Math.round((mi.totalMem - mi.availMem) * 100.0 / mi.totalMem));
                }
            }
        } catch (Throwable ignored) {}

        boolean connected = false;
        boolean wifi = false;
        try {
            ConnectivityManager cm = (ConnectivityManager) ctx.getSystemService(Context.CONNECTIVITY_SERVICE);
            if (cm != null) {
                Network active = cm.getActiveNetwork();
                NetworkCapabilities caps = active != null ? cm.getNetworkCapabilities(active) : null;
                if (caps != null) {
                    connected = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET);
                    wifi = caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI);
                }
            }
        } catch (Throwable ignored) {}

        boolean autoRotate = false;
        try {
            autoRotate = Settings.System.getInt(
                ctx.getContentResolver(), Settings.System.ACCELEROMETER_ROTATION, 0
            ) == 1;
        } catch (Throwable ignored) {}

        return new Snapshot(batPct, charging, brightPct, volPct, muted, ramPct, connected, wifi, autoRotate);
    }

    public static int readBrightnessPct(Context ctx) {
        try {
            int raw = Settings.System.getInt(ctx.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS, 128);
            return clampPct(Math.round(raw * 100f / 255f));
        } catch (Throwable ignored) {
            return 50;
        }
    }

    public static boolean writeBrightnessPct(Context ctx, int pct) {
        if (!Settings.System.canWrite(ctx)) return false;
        try {
            int clamped = clampPct(pct);
            int raw = Math.max(2, Math.min(255, Math.round(clamped * 255f / 100f)));
            Settings.System.putInt(
                ctx.getContentResolver(),
                Settings.System.SCREEN_BRIGHTNESS_MODE,
                Settings.System.SCREEN_BRIGHTNESS_MODE_MANUAL
            );
            Settings.System.putInt(ctx.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS, raw);
            return true;
        } catch (Throwable ignored) {
            return false;
        }
    }

    public static boolean setAutoRotate(Context ctx, boolean enabled) {
        if (!Settings.System.canWrite(ctx)) return false;
        try {
            Settings.System.putInt(
                ctx.getContentResolver(),
                Settings.System.ACCELEROMETER_ROTATION,
                enabled ? 1 : 0
            );
            return true;
        } catch (Throwable ignored) {
            return false;
        }
    }

    private static int clampPct(int v) {
        return Math.max(0, Math.min(100, v));
    }
}
