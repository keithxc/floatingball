package com.keithxc.floatingball.core;

import android.content.Context;
import android.content.SharedPreferences;

/** Persistent settings for FloatingBall Android (launcher + floating orb). */
public final class LauncherConfig {
    public static final String VERSION = "0.2.0";
    public static final String PREFS_NAME = "floatingball_launcher_prefs";
    public static final String KEY_HAPTICS = "haptics";
    public static final String KEY_ORB_ENABLED = "orb_enabled";
    public static final String KEY_ORB_LEFT_EDGE = "orb_left_edge";
    public static final String KEY_ORB_Y_FRACTION = "orb_y_fraction";
    public static final String KEY_ORB_TUCKED = "orb_tucked";
    public static final String KEY_HIDE_LAUNCHER_STATUS_BAR = "hide_launcher_status_bar";

    private LauncherConfig() {}

    public static SharedPreferences prefs(Context context) {
        return context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
    }

    public static boolean isHapticsEnabled(Context context) {
        return prefs(context).getBoolean(KEY_HAPTICS, true);
    }

    public static void setHapticsEnabled(Context context, boolean enabled) {
        prefs(context).edit().putBoolean(KEY_HAPTICS, enabled).apply();
    }

    public static boolean isOrbEnabled(Context context) {
        return prefs(context).getBoolean(KEY_ORB_ENABLED, true);
    }

    public static void setOrbEnabled(Context context, boolean enabled) {
        prefs(context).edit().putBoolean(KEY_ORB_ENABLED, enabled).apply();
    }

    public static boolean isOrbLeftEdge(Context context) {
        return prefs(context).getBoolean(KEY_ORB_LEFT_EDGE, false);
    }

    public static void setOrbLeftEdge(Context context, boolean leftEdge) {
        prefs(context).edit().putBoolean(KEY_ORB_LEFT_EDGE, leftEdge).apply();
    }

    public static float getOrbYFraction(Context context) {
        float v = prefs(context).getFloat(KEY_ORB_Y_FRACTION, 0.54f);
        return Math.max(0.12f, Math.min(0.86f, v));
    }

    public static void setOrbYFraction(Context context, float fraction) {
        float clamped = Math.max(0.12f, Math.min(0.86f, fraction));
        prefs(context).edit().putFloat(KEY_ORB_Y_FRACTION, clamped).apply();
    }

    public static boolean isOrbTucked(Context context) {
        return prefs(context).getBoolean(KEY_ORB_TUCKED, false);
    }

    public static void setOrbTucked(Context context, boolean tucked) {
        prefs(context).edit().putBoolean(KEY_ORB_TUCKED, tucked).apply();
    }

    public static boolean isHideLauncherStatusBar(Context context) {
        return prefs(context).getBoolean(KEY_HIDE_LAUNCHER_STATUS_BAR, true);
    }

    public static void setHideLauncherStatusBar(Context context, boolean hide) {
        prefs(context).edit().putBoolean(KEY_HIDE_LAUNCHER_STATUS_BAR, hide).apply();
    }
}
