package com.keithxc.floatingball.orb;

import android.app.usage.UsageEvents;
import android.app.usage.UsageStats;
import android.app.usage.UsageStatsManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.LauncherActivityInfo;
import android.content.pm.LauncherApps;
import android.content.pm.PackageManager;
import android.graphics.drawable.Drawable;
import android.os.Process;
import com.keithxc.floatingball.home.AppCatalogLoader;
import com.keithxc.floatingball.home.UsageStatsReader;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Deque;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Tracks recently opened / active user apps in real time via AccessibilityService window events,
 * cold-start seeded from Android UsageStatsManager and validated against launchable activities.
 */
public final class RecentAppsTracker {
    private static final int MAX_TRACKED = 30;
    private static final long SEED_EVENTS_WINDOW_MS = 24L * 60L * 60L * 1000L;
    private static final long SEED_STATS_WINDOW_MS = 7L * 24L * 60L * 60L * 1000L;

    public static final class AppEntry {
        public final String packageName;
        public final String label;
        public final ComponentName component;
        public final Drawable icon;

        public AppEntry(String packageName, String label, ComponentName component, Drawable icon) {
            this.packageName = packageName;
            this.label = label;
            this.component = component;
            this.icon = icon;
        }
    }

    /** Pure JVM-testable MRU stack separating active foreground app from switchable targets. */
    public static final class MruStack {
        private final Deque<String> order = new ArrayDeque<>();
        private String currentForeground;
        private final int maxEntries;

        public MruStack(int maxEntries) {
            this.maxEntries = Math.max(2, maxEntries);
        }

        public synchronized void recordForeground(String pkg, String selfPkg) {
            if (pkg == null || pkg.isEmpty()) return;
            if (pkg.equals(selfPkg)) {
                currentForeground = null;
                return;
            }
            if (isTransientSystemPackage(pkg)) return;
            currentForeground = pkg;
            order.remove(pkg);
            order.addFirst(pkg);
            while (order.size() > maxEntries) order.removeLast();
        }

        public synchronized void seedBackfill(List<String> chronologicalNewestFirst, String selfPkg) {
            if (chronologicalNewestFirst == null) return;
            for (String pkg : chronologicalNewestFirst) {
                if (pkg == null || pkg.isEmpty() || pkg.equals(selfPkg) || isTransientSystemPackage(pkg)) continue;
                if (!order.contains(pkg) && order.size() < maxEntries) {
                    order.addLast(pkg);
                }
            }
        }

        public synchronized void promoteLaunched(String pkg, String selfPkg) {
            recordForeground(pkg, selfPkg);
        }

        public synchronized String getCurrentForeground() {
            return currentForeground;
        }

        public synchronized List<String> getSwitchTargets(int limit) {
            List<String> result = new ArrayList<>();
            if (limit <= 0) return result;
            for (String pkg : order) {
                if (pkg.equals(currentForeground)) continue;
                result.add(pkg);
                if (result.size() >= limit) break;
            }
            return result;
        }

        public synchronized String getLastApp() {
            List<String> targets = getSwitchTargets(1);
            return targets.isEmpty() ? null : targets.get(0);
        }

        public synchronized void clear() {
            order.clear();
            currentForeground = null;
        }
    }

    private static final RecentAppsTracker INSTANCE = new RecentAppsTracker();

    private final MruStack stack = new MruStack(MAX_TRACKED);
    private final Map<String, AppEntry> metaCache = new HashMap<>();
    private final Set<String> launchablePackages = new HashSet<>();
    private volatile long lastCatalogRefreshMs = 0L;
    private volatile boolean seeded = false;

    private RecentAppsTracker() {}

    public static RecentAppsTracker get() {
        return INSTANCE;
    }

    public static boolean isTransientSystemPackage(String pkg) {
        if (pkg == null || pkg.isEmpty()) return true;
        return "android".equals(pkg)
            || "com.android.systemui".equals(pkg)
            || "com.google.android.inputmethod.latin".equals(pkg)
            || "com.samsung.android.honeyboard".equals(pkg)
            || "com.android.permissioncontroller".equals(pkg)
            || "com.google.android.permissioncontroller".equals(pkg)
            || "com.samsung.android.app.cocktailbarservice".equals(pkg)
            || "com.sec.android.app.launcher".equals(pkg)
            || "com.fooview.android.fooview".equals(pkg)
            || pkg.contains(".inputmethod");
    }

    public void onWindowPackageChanged(Context ctx, String pkg) {
        if (ctx == null || pkg == null || pkg.isEmpty()) return;
        String selfPkg = ctx.getPackageName();
        if (pkg.equals(selfPkg)) {
            stack.recordForeground(pkg, selfPkg);
            return;
        }
        if (isTransientSystemPackage(pkg)) return;
        ensureCatalogFresh(ctx, false);
        boolean launchable;
        synchronized (launchablePackages) {
            launchable = launchablePackages.contains(pkg);
        }
        if (!launchable) {
            // Package may have been installed recently; verify directly before ignoring.
            if (ctx.getPackageManager().getLaunchIntentForPackage(pkg) != null) {
                synchronized (launchablePackages) { launchablePackages.add(pkg); }
                launchable = true;
            }
        }
        if (launchable) {
            stack.recordForeground(pkg, selfPkg);
        }
    }

    public void seedFromUsageIfNeeded(Context ctx, boolean force) {
        if (ctx == null) return;
        if (seeded && !force) return;
        seeded = true;
        ensureCatalogFresh(ctx, force);
        if (!UsageStatsReader.hasPermission(ctx)) return;
        try {
            UsageStatsManager usm = (UsageStatsManager) ctx.getSystemService(Context.USAGE_STATS_SERVICE);
            if (usm == null) return;
            long now = System.currentTimeMillis();
            List<String> newestFirst = new ArrayList<>();
            Set<String> seen = new HashSet<>();

            UsageEvents events = usm.queryEvents(now - SEED_EVENTS_WINDOW_MS, now);
            if (events != null) {
                List<String> chronological = new ArrayList<>();
                UsageEvents.Event ev = new UsageEvents.Event();
                while (events.hasNextEvent()) {
                    events.getNextEvent(ev);
                    if (ev.getEventType() == UsageEvents.Event.ACTIVITY_RESUMED) {
                        String pkg = ev.getPackageName();
                        if (pkg != null && !pkg.isEmpty()) chronological.add(pkg);
                    }
                }
                for (int i = chronological.size() - 1; i >= 0; i--) {
                    String pkg = chronological.get(i);
                    if (seen.add(pkg) && isLaunchable(pkg)) newestFirst.add(pkg);
                }
            }

            Map<String, UsageStats> stats = usm.queryAndAggregateUsageStats(now - SEED_STATS_WINDOW_MS, now);
            if (stats != null && !stats.isEmpty()) {
                List<UsageStats> sorted = new ArrayList<>(stats.values());
                Collections.sort(sorted, Comparator.comparingLong(UsageStats::getLastTimeUsed).reversed());
                for (UsageStats st : sorted) {
                    if (st == null || st.getLastTimeUsed() <= 0L) continue;
                    String pkg = st.getPackageName();
                    if (seen.add(pkg) && isLaunchable(pkg)) newestFirst.add(pkg);
                }
            }
            stack.seedBackfill(newestFirst, ctx.getPackageName());
        } catch (Throwable ignored) {}
    }

    public List<AppEntry> getRecentEntries(Context ctx, int limit) {
        seedFromUsageIfNeeded(ctx, false);
        ensureCatalogFresh(ctx, false);
        List<String> pkgs = stack.getSwitchTargets(limit);
        List<AppEntry> entries = new ArrayList<>(pkgs.size());
        for (String pkg : pkgs) {
            AppEntry entry = resolveEntry(ctx, pkg);
            if (entry != null) entries.add(entry);
        }
        return entries;
    }

    public String getLastAppPackage(Context ctx) {
        seedFromUsageIfNeeded(ctx, false);
        return stack.getLastApp();
    }

    public boolean switchToPackage(Context ctx, String pkg) {
        if (ctx == null || pkg == null || pkg.isEmpty()) return false;
        AppEntry entry = resolveEntry(ctx, pkg);
        try {
            LauncherApps la = ctx.getSystemService(LauncherApps.class);
            if (la != null && entry != null && entry.component != null) {
                la.startMainActivity(entry.component, Process.myUserHandle(), null, null);
                stack.promoteLaunched(pkg, ctx.getPackageName());
                return true;
            }
        } catch (Throwable ignored) {}
        try {
            Intent launch = ctx.getPackageManager().getLaunchIntentForPackage(pkg);
            if (launch == null) return false;
            launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
            ctx.startActivity(launch);
            stack.promoteLaunched(pkg, ctx.getPackageName());
            return true;
        } catch (Throwable ignored) {
            return false;
        }
    }

    private boolean isLaunchable(String pkg) {
        synchronized (launchablePackages) {
            return launchablePackages.contains(pkg);
        }
    }

    private void ensureCatalogFresh(Context ctx, boolean force) {
        long now = System.currentTimeMillis();
        if (!force && now - lastCatalogRefreshMs < 60_000L && !launchablePackages.isEmpty()) return;
        lastCatalogRefreshMs = now;
        try {
            LauncherApps la = ctx.getSystemService(LauncherApps.class);
            if (la == null) return;
            List<LauncherActivityInfo> list = la.getActivityList(null, Process.myUserHandle());
            Set<String> fresh = new HashSet<>();
            if (list != null) {
                for (LauncherActivityInfo info : list) {
                    ComponentName c = info.getComponentName();
                    if (c != null) fresh.add(c.getPackageName());
                }
            }
            synchronized (launchablePackages) {
                launchablePackages.clear();
                launchablePackages.addAll(fresh);
            }
            synchronized (metaCache) {
                Iterator<String> it = metaCache.keySet().iterator();
                while (it.hasNext()) {
                    if (!fresh.contains(it.next())) it.remove();
                }
            }
        } catch (Throwable ignored) {}
    }

    private AppEntry resolveEntry(Context ctx, String pkg) {
        synchronized (metaCache) {
            AppEntry cached = metaCache.get(pkg);
            if (cached != null) return cached;
        }
        try {
            ComponentName comp = null;
            String label = pkg;
            LauncherApps la = ctx.getSystemService(LauncherApps.class);
            if (la != null) {
                List<LauncherActivityInfo> list = la.getActivityList(pkg, Process.myUserHandle());
                if (list != null && !list.isEmpty()) {
                    LauncherActivityInfo info = list.get(0);
                    comp = info.getComponentName();
                    CharSequence raw = info.getLabel();
                    if (raw != null && raw.length() > 0) label = raw.toString().trim();
                }
            }
            if (comp == null) {
                PackageManager pm = ctx.getPackageManager();
                Intent i = pm.getLaunchIntentForPackage(pkg);
                if (i == null || i.getComponent() == null) return null;
                comp = i.getComponent();
                try {
                    CharSequence raw = pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0));
                    if (raw != null && raw.length() > 0) label = raw.toString().trim();
                } catch (Throwable ignored) {}
            }
            Drawable icon = AppCatalogLoader.loadIsolatedIcon(ctx, comp, pkg);
            AppEntry created = new AppEntry(pkg, label, comp, icon);
            synchronized (metaCache) {
                metaCache.put(pkg, created);
            }
            return created;
        } catch (Throwable ignored) {
            return null;
        }
    }
}
