package com.keithxc.floatingball.home;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.LauncherActivityInfo;
import android.content.pm.LauncherApps;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.icu.text.Transliterator;
import android.os.Process;
import android.os.UserHandle;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * Loads installed launcher activities via LauncherApps + PackageManager (deduplicated for the
 * current user profile) and computes a fast fingerprint so newly installed or updated apps are
 * never missed even if the launcher process stays alive across installs.
 */
public final class AppCatalogLoader {
    private static final String TRAD_TO_SIMP_TRANSFORM = "Traditional-Simplified";
    private static volatile Transliterator simpTransliterator;
    private static volatile boolean simpTried;

    private AppCatalogLoader() {}

    static List<AppIndex.AppItem> loadItems(
        Context context, AppIndex index, Map<String, Character> pkgToShortcut, Set<String> preloadIconPkgs
    ) {
        PackageManager pm = context.getPackageManager();
        List<AppIndex.AppItem> loaded = new ArrayList<>();
        Set<String> seenComp = new HashSet<>();

        LauncherApps launcherApps = context.getSystemService(LauncherApps.class);
        if (launcherApps != null) {
            try {
                UserHandle selfUser = Process.myUserHandle();
                List<LauncherActivityInfo> activities = launcherApps.getActivityList(null, selfUser);
                if (activities != null) {
                    for (LauncherActivityInfo info : activities) {
                        ComponentName comp = info.getComponentName();
                        if (comp == null) continue;
                        String pkg = comp.getPackageName();
                        String compKey = pkg + "/" + comp.getClassName();
                        if (!seenComp.add(compKey)) continue;
                        CharSequence rawLabel = info.getLabel();
                        String label = rawLabel != null ? rawLabel.toString().trim() : pkg;
                        if (label.isEmpty()) label = pkg;
                        char sc = pkgToShortcut.containsKey(pkg) ? pkgToShortcut.get(pkg) : 0;
                        Drawable icon = null;
                        if (preloadIconPkgs.contains(pkg)) {
                            try { icon = rasterizeIcon(context, info.getBadgedIcon(0)); }
                            catch (Throwable ignored) {}
                        }
                        loaded.add(index.createItem(label, pkg, comp, icon, sc));
                    }
                }
            } catch (Throwable ignored) {
                // Fall through to PackageManager query below.
            }
        }

        Intent mainIntent = new Intent(Intent.ACTION_MAIN, null);
        mainIntent.addCategory(Intent.CATEGORY_LAUNCHER);
        List<ResolveInfo> resolved = pm.queryIntentActivities(mainIntent, 0);
        if (resolved != null) {
            for (ResolveInfo ri : resolved) {
                if (ri.activityInfo == null) continue;
                String pkg = ri.activityInfo.packageName;
                String cls = ri.activityInfo.name;
                String compKey = pkg + "/" + cls;
                if (!seenComp.add(compKey)) continue;
                CharSequence rawLabel = ri.loadLabel(pm);
                String label = rawLabel != null ? rawLabel.toString().trim() : pkg;
                if (label.isEmpty()) label = pkg;
                char sc = pkgToShortcut.containsKey(pkg) ? pkgToShortcut.get(pkg) : 0;
                Drawable icon = null;
                if (preloadIconPkgs.contains(pkg)) {
                    try { icon = rasterizeIcon(context, ri.loadIcon(pm)); }
                    catch (Throwable ignored) {}
                }
                loaded.add(index.createItem(label, pkg, new ComponentName(pkg, cls), icon, sc));
            }
        }
        return loaded;
    }

    /**
     * Loads a fresh, isolated BitmapDrawable for an app via LauncherApps -> ActivityIcon ->
     * ApplicationIcon -> DefaultActivityIcon so no app ever renders blank and views/preview pills
     * never clobber each other's shared Drawable bounds or alpha.
     */
    public static Drawable loadIsolatedIcon(Context context, ComponentName component, String packageName) {
        Drawable raw = null;
        try {
            LauncherApps la = context.getSystemService(LauncherApps.class);
            if (la != null && packageName != null) {
                List<LauncherActivityInfo> list = la.getActivityList(packageName, Process.myUserHandle());
                if (list != null) {
                    for (LauncherActivityInfo info : list) {
                        if (component == null || component.equals(info.getComponentName())) {
                            raw = info.getBadgedIcon(0);
                            if (raw != null) break;
                        }
                    }
                    if (raw == null && !list.isEmpty()) raw = list.get(0).getBadgedIcon(0);
                }
            }
        } catch (Throwable ignored) {}
        PackageManager pm = context.getPackageManager();
        if (raw == null && component != null) {
            try { raw = pm.getActivityIcon(component); }
            catch (Throwable ignored) {}
        }
        if (raw == null && packageName != null) {
            try { raw = pm.getApplicationIcon(packageName); }
            catch (Throwable ignored) {}
        }
        if (raw == null) {
            try { raw = pm.getDefaultActivityIcon(); }
            catch (Throwable ignored) {}
        }
        return rasterizeIcon(context, raw);
    }

    public static Drawable cloneForView(Context context, Drawable src) {
        if (src == null) return null;
        if (src instanceof BitmapDrawable) {
            Bitmap bmp = ((BitmapDrawable) src).getBitmap();
            if (bmp != null && !bmp.isRecycled()) {
                return new BitmapDrawable(context.getResources(), bmp);
            }
        }
        Drawable.ConstantState cs = src.getConstantState();
        return cs != null ? cs.newDrawable(context.getResources()).mutate() : src;
    }

    private static Drawable rasterizeIcon(Context context, Drawable src) {
        if (src == null) return null;
        try {
            int size = Math.max(96, Math.round(40f * Math.max(1f, context.getResources().getDisplayMetrics().density)));
            size = Math.min(size, 144);
            Bitmap bmp = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
            Canvas canvas = new Canvas(bmp);
            Drawable copy = src.getConstantState() != null ? src.getConstantState().newDrawable().mutate() : src;
            copy.setBounds(0, 0, size, size);
            copy.draw(canvas);
            return new BitmapDrawable(context.getResources(), bmp);
        } catch (Throwable ignored) {
            return src;
        }
    }

    /**
     * Fast snapshot signature of all current launcher components + package update timestamps.
     * Detects newly installed, uninstalled, updated, enabled/disabled, or renamed apps on resume.
     */
    static String catalogFingerprint(Context context) {
        PackageManager pm = context.getPackageManager();
        Set<String> keys = new HashSet<>();
        LauncherApps launcherApps = context.getSystemService(LauncherApps.class);
        if (launcherApps != null) {
            try {
                List<LauncherActivityInfo> list = launcherApps.getActivityList(null, Process.myUserHandle());
                if (list != null) {
                    for (LauncherActivityInfo info : list) {
                        ComponentName c = info.getComponentName();
                        if (c == null) continue;
                        long updated = info.getApplicationInfo() != null ? packageUpdateTime(pm, c.getPackageName()) : 0L;
                        keys.add(c.flattenToShortString() + "@" + updated + ":" + info.getLabel());
                    }
                }
            } catch (Throwable ignored) {}
        }
        Intent mainIntent = new Intent(Intent.ACTION_MAIN, null);
        mainIntent.addCategory(Intent.CATEGORY_LAUNCHER);
        List<ResolveInfo> resolved = pm.queryIntentActivities(mainIntent, 0);
        if (resolved != null) {
            for (ResolveInfo ri : resolved) {
                if (ri.activityInfo == null) continue;
                String pkg = ri.activityInfo.packageName;
                ComponentName c = new ComponentName(pkg, ri.activityInfo.name);
                keys.add(c.flattenToShortString() + "@" + packageUpdateTime(pm, pkg));
            }
        }
        List<String> sorted = new ArrayList<>(keys);
        Collections.sort(sorted);
        StringBuilder sb = new StringBuilder(sorted.size() * 24);
        sb.append(Locale.getDefault().toLanguageTag()).append('|').append(sorted.size()).append('|');
        int hash = 17;
        for (String s : sorted) hash = 31 * hash + s.hashCode();
        sb.append(hash);
        return sb.toString();
    }

    private static long packageUpdateTime(PackageManager pm, String pkg) {
        try {
            PackageInfo pi = pm.getPackageInfo(pkg, 0);
            return pi != null ? pi.lastUpdateTime : 0L;
        } catch (Throwable ignored) {
            return 0L;
        }
    }

    static String toSimplifiedHan(String value) {
        if (value == null || value.isEmpty() || !XiaoheShuangpin.hasHan(value)) return "";
        Transliterator tr = getSimpTransliterator();
        if (tr == null) return "";
        try {
            synchronized (tr) {
                String out = AppIndex.normalizeSearch(tr.transliterate(value));
                return out;
            }
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static synchronized Transliterator getSimpTransliterator() {
        if (!simpTried) {
            simpTried = true;
            try {
                simpTransliterator = Transliterator.getInstance(TRAD_TO_SIMP_TRANSFORM);
            } catch (Throwable ignored) {
                simpTransliterator = null;
            }
        }
        return simpTransliterator;
    }
}
