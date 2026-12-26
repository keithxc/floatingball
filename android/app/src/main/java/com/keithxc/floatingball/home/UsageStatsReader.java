package com.keithxc.floatingball.home;

import android.app.AppOpsManager;
import android.app.usage.UsageEvents;
import android.app.usage.UsageStats;
import android.app.usage.UsageStatsManager;
import android.content.Context;
import android.os.Process;
import java.util.HashMap;
import java.util.Map;

/**
 * Reads authentic system-wide app usage via Android's UsageStatsManager (last 7-14 days) so
 * frequent apps and row heatmap depth reflect real usage across the phone rather than hardcoded
 * defaults. Returns an empty map cleanly when PACKAGE_USAGE_STATS is not granted.
 */
public final class UsageStatsReader {
    private static final long DAY_MS = 24L * 60L * 60L * 1000L;
    private static final long EVENTS_WINDOW_MS = 7L * DAY_MS;
    private static final long STATS_WINDOW_MS = 14L * DAY_MS;

    private UsageStatsReader() {}

    public static boolean hasPermission(Context ctx) {
        try {
            AppOpsManager ops = (AppOpsManager) ctx.getSystemService(Context.APP_OPS_SERVICE);
            if (ops == null) return false;
            int mode = ops.unsafeCheckOpNoThrow(
                AppOpsManager.OPSTR_GET_USAGE_STATS, Process.myUid(), ctx.getPackageName()
            );
            return mode == AppOpsManager.MODE_ALLOWED;
        } catch (Throwable ignored) {
            return false;
        }
    }

    static Map<String, Integer> readUsageScores(Context ctx) {
        Map<String, Integer> scores = new HashMap<>();
        if (!hasPermission(ctx)) return scores;
        try {
            UsageStatsManager usm = (UsageStatsManager) ctx.getSystemService(Context.USAGE_STATS_SERVICE);
            if (usm == null) return scores;
            long now = System.currentTimeMillis();

            Map<String, Integer> eventLaunches = new HashMap<>();
            UsageEvents events = usm.queryEvents(now - EVENTS_WINDOW_MS, now);
            if (events != null) {
                UsageEvents.Event ev = new UsageEvents.Event();
                String prevPkg = null;
                while (events.hasNextEvent()) {
                    events.getNextEvent(ev);
                    if (ev.getEventType() == UsageEvents.Event.ACTIVITY_RESUMED) {
                        String pkg = ev.getPackageName();
                        if (pkg != null && !pkg.isEmpty() && !pkg.equals(prevPkg)) {
                            eventLaunches.put(pkg, eventLaunches.getOrDefault(pkg, 0) + 1);
                            prevPkg = pkg;
                        }
                    }
                }
            }

            Map<String, UsageStats> agg = usm.queryAndAggregateUsageStats(now - STATS_WINDOW_MS, now);
            Map<String, Long> fgMs = new HashMap<>();
            Map<String, Long> lastUsed = new HashMap<>();
            if (agg != null) {
                for (Map.Entry<String, UsageStats> e : agg.entrySet()) {
                    UsageStats st = e.getValue();
                    if (st == null) continue;
                    long fg = st.getTotalTimeInForeground();
                    long last = st.getLastTimeUsed();
                    if (fg > 0L || last >= now - STATS_WINDOW_MS) {
                        fgMs.put(e.getKey(), fg);
                        lastUsed.put(e.getKey(), last);
                    }
                }
            }

            String selfPkg = ctx.getPackageName();
            for (String pkg : eventLaunches.keySet()) {
                if (pkg.equals(selfPkg)) continue;
                int s = computeScore(
                    eventLaunches.getOrDefault(pkg, 0),
                    fgMs.getOrDefault(pkg, 0L),
                    lastUsed.getOrDefault(pkg, 0L),
                    now
                );
                if (s > 0) scores.put(pkg, s);
            }
            for (String pkg : fgMs.keySet()) {
                if (pkg.equals(selfPkg) || scores.containsKey(pkg)) continue;
                int s = computeScore(0, fgMs.getOrDefault(pkg, 0L), lastUsed.getOrDefault(pkg, 0L), now);
                if (s > 0) scores.put(pkg, s);
            }
        } catch (Throwable ignored) {}
        return scores;
    }

    /** Combines recent foreground launches, foreground duration, and recency into a positive score. */
    static int computeScore(int recentLaunches, long foregroundMs, long lastUsedMs, long nowMs) {
        if (recentLaunches <= 0 && foregroundMs < 10_000L) return 0;
        int score = recentLaunches * 3;
        int fgMinutes = (int) (Math.max(0L, foregroundMs) / 60_000L);
        score += Math.min(25, (fgMinutes + 1) / 2);
        if (lastUsedMs > 0L && nowMs > lastUsedMs) {
            long ageMs = nowMs - lastUsedMs;
            if (ageMs <= DAY_MS) score += 2;
            else if (ageMs <= 3L * DAY_MS) score += 1;
        }
        return score;
    }

    static Map<String, Integer> mergeScores(
        Map<String, Integer> systemScores, Map<String, Integer> localCounts, String selfPkg
    ) {
        Map<String, Integer> merged = new HashMap<>();
        if (systemScores != null) {
            for (Map.Entry<String, Integer> e : systemScores.entrySet()) {
                if (e.getKey() != null && !e.getKey().equals(selfPkg) && e.getValue() != null && e.getValue() > 0) {
                    merged.put(e.getKey(), e.getValue());
                }
            }
        }
        if (localCounts != null) {
            for (Map.Entry<String, Integer> e : localCounts.entrySet()) {
                if (e.getKey() == null || e.getKey().equals(selfPkg) || e.getValue() == null || e.getValue() <= 0) continue;
                int boosted = e.getValue() * 4;
                merged.put(e.getKey(), merged.getOrDefault(e.getKey(), 0) + boosted);
            }
        }
        return merged;
    }
}
