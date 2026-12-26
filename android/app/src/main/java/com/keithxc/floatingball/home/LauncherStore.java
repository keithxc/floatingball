package com.keithxc.floatingball.home;

import android.content.Context;
import android.content.SharedPreferences;
import com.keithxc.floatingball.core.LauncherConfig;
import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Persists launcher launch-frequency history and computes the top frequent apps strictly from
 * real usage (Android UsageStats + launcher opens), capped at 2 rows x 5 columns = 10 apps.
 * Never injects hardcoded default apps that the user has not actually used.
 */
final class LauncherStore {
    static final int FREQUENT_COLUMNS = 5;
    static final int FREQUENT_MAX_ROWS = 2;
    static final int MAX_FREQUENT = FREQUENT_COLUMNS * FREQUENT_MAX_ROWS;

    private static final String KEY_LAUNCH_COUNTS = "launcher_launch_counts";
    private static final String KEY_SUPPRESSED = "launcher_suppressed_defaults";

    private LauncherStore() {}

    static Map<String, Integer> getLaunchCounts(Context context) {
        return decodeCounts(LauncherConfig.prefs(context).getString(KEY_LAUNCH_COUNTS, ""));
    }

    static Map<String, Integer> getEffectiveUsageScores(Context context) {
        Map<String, Integer> systemScores = UsageStatsReader.readUsageScores(context);
        Map<String, Integer> localCounts = getLaunchCounts(context);
        Map<String, Integer> merged = UsageStatsReader.mergeScores(systemScores, localCounts, context.getPackageName());
        Set<String> suppressed = getSuppressed(context);
        for (String pkg : suppressed) merged.remove(pkg);
        return merged;
    }

    static int bumpLaunchCount(Context context, String packageName) {
        if (packageName == null || packageName.isEmpty()) return 0;
        SharedPreferences prefs = LauncherConfig.prefs(context);
        Map<String, Integer> counts = decodeCounts(prefs.getString(KEY_LAUNCH_COUNTS, ""));
        int next = Math.min(Integer.MAX_VALUE - 1, counts.getOrDefault(packageName, 0) + 1);
        counts.put(packageName, next);
        Set<String> suppressed = new LinkedHashSet<>(decodeList(prefs.getString(KEY_SUPPRESSED, "")));
        suppressed.remove(packageName);
        prefs.edit()
            .putString(KEY_LAUNCH_COUNTS, encodeCounts(counts))
            .putString(KEY_SUPPRESSED, encodeList(new ArrayList<>(suppressed)))
            .apply();
        return next;
    }

    static void removeFromFrequent(Context context, String packageName) {
        if (packageName == null || packageName.isEmpty()) return;
        SharedPreferences prefs = LauncherConfig.prefs(context);
        Map<String, Integer> counts = decodeCounts(prefs.getString(KEY_LAUNCH_COUNTS, ""));
        counts.remove(packageName);
        Set<String> suppressed = new LinkedHashSet<>(decodeList(prefs.getString(KEY_SUPPRESSED, "")));
        suppressed.add(packageName);
        prefs.edit()
            .putString(KEY_LAUNCH_COUNTS, encodeCounts(counts))
            .putString(KEY_SUPPRESSED, encodeList(new ArrayList<>(suppressed)))
            .apply();
    }

    static void resetFrequent(Context context) {
        LauncherConfig.prefs(context).edit()
            .remove(KEY_LAUNCH_COUNTS)
            .remove(KEY_SUPPRESSED)
            .apply();
    }

    static List<String> getFrequentPackages(
        Context context, Collection<String> installedPackages, Map<String, Integer> effectiveScores
    ) {
        return selectFrequent(installedPackages, effectiveScores, getSuppressed(context), MAX_FREQUENT);
    }

    /** Ranks only apps with positive real usage scores, strictly capped at {@code limit}. */
    static List<String> selectFrequent(
        Collection<String> installedPackages, Map<String, Integer> usageScores,
        Collection<String> suppressedPkgs, int limit
    ) {
        if (limit <= 0 || installedPackages == null || installedPackages.isEmpty()
                || usageScores == null || usageScores.isEmpty()) {
            return new ArrayList<>();
        }
        Set<String> installed = new LinkedHashSet<>(installedPackages);
        Set<String> suppressed = suppressedPkgs == null ? new LinkedHashSet<>() : new LinkedHashSet<>(suppressedPkgs);
        List<Map.Entry<String, Integer>> entries = new ArrayList<>();
        for (Map.Entry<String, Integer> e : usageScores.entrySet()) {
            String pkg = e.getKey();
            if (pkg == null || e.getValue() == null || e.getValue() <= 0) continue;
            if (!installed.contains(pkg) || suppressed.contains(pkg)) continue;
            if (isOtherLauncher(pkg)) continue;
            entries.add(e);
        }
        entries.sort((a, b) -> {
            int cmp = Integer.compare(b.getValue(), a.getValue());
            return cmp != 0 ? cmp : a.getKey().compareTo(b.getKey());
        });
        List<String> ranked = new ArrayList<>(Math.min(limit, entries.size()));
        for (int i = 0; i < entries.size() && ranked.size() < limit; i++) {
            ranked.add(entries.get(i).getKey());
        }
        return ranked;
    }

    private static boolean isOtherLauncher(String pkg) {
        return "com.sec.android.app.launcher".equals(pkg)
            || "bitpit.launcher".equals(pkg)
            || "com.keithxc.keydeck".equals(pkg)
            || "com.keithxc.floatingball".equals(pkg);
    }

    private static Set<String> getSuppressed(Context context) {
        return new LinkedHashSet<>(decodeList(LauncherConfig.prefs(context).getString(KEY_SUPPRESSED, "")));
    }

    static List<String> decodeList(String raw) {
        List<String> out = new ArrayList<>();
        if (raw == null || raw.isEmpty()) return out;
        Set<String> seen = new LinkedHashSet<>();
        for (String part : raw.split(",")) {
            String trimmed = part.trim();
            if (!trimmed.isEmpty() && seen.add(trimmed)) out.add(trimmed);
        }
        return out;
    }

    static String encodeList(List<String> list) {
        StringBuilder sb = new StringBuilder();
        for (String item : list) {
            if (item == null || item.trim().isEmpty()) continue;
            if (sb.length() > 0) sb.append(',');
            sb.append(item.trim());
        }
        return sb.toString();
    }

    static Map<String, Integer> decodeCounts(String raw) {
        Map<String, Integer> out = new HashMap<>();
        if (raw == null || raw.isEmpty()) return out;
        for (String entry : raw.split(";")) {
            int eq = entry.indexOf('=');
            if (eq <= 0 || eq >= entry.length() - 1) continue;
            String key = entry.substring(0, eq).trim();
            try {
                int val = Integer.parseInt(entry.substring(eq + 1).trim());
                if (!key.isEmpty() && val > 0) out.put(key, val);
            } catch (NumberFormatException ignored) {}
        }
        return out;
    }

    static String encodeCounts(Map<String, Integer> counts) {
        StringBuilder sb = new StringBuilder();
        for (Map.Entry<String, Integer> e : counts.entrySet()) {
            if (e.getKey() == null || e.getKey().isEmpty() || e.getValue() == null || e.getValue() <= 0) continue;
            if (sb.length() > 0) sb.append(';');
            sb.append(e.getKey()).append('=').append(e.getValue());
        }
        return sb.toString();
    }
}
