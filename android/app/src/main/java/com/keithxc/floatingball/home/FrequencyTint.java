package com.keithxc.floatingball.home;

import java.util.Map;

/**
 * Pure log-normalized usage-frequency heatmap tinting for OLED launcher rows and frequent tiles.
 * Keeps unused apps quiet against pure black while progressively deepening/illuminating
 * frequently opened apps with an ocean-teal sheen without clashing with scrub/search selection.
 */
final class FrequencyTint {
    static final int FILL_COLD = 0xFF0B0E13;
    static final int FILL_HOT = 0xFF17333C;
    static final int BORDER_COLD = 0xFF1A1F2A;
    static final int BORDER_HOT = 0xFF2E6872;
    private static final int MIN_SCALE_MAX = 6;

    private FrequencyTint() {}

    static int maxCount(Map<String, Integer> launchCounts) {
        if (launchCounts == null || launchCounts.isEmpty()) return 0;
        int max = 0;
        for (Integer v : launchCounts.values()) {
            if (v != null && v > max) max = v;
        }
        return max;
    }

    /** Returns normalized visual heat in [0, 1] using a smooth log1p curve. */
    static float heat(int count, int maxCount) {
        if (count <= 0) return 0f;
        int denom = Math.max(MIN_SCALE_MAX, Math.max(count, maxCount));
        double ratio = Math.log1p(count) / Math.log1p(denom);
        return (float) Math.max(0.0, Math.min(1.0, ratio));
    }

    static int fillColor(float heat) {
        return lerpRgb(FILL_COLD, FILL_HOT, heat);
    }

    static int borderColor(float heat) {
        return lerpRgb(BORDER_COLD, BORDER_HOT, heat);
    }

    private static int lerpRgb(int a, int b, float t) {
        float c = Math.max(0f, Math.min(1f, t));
        int ar = (a >>> 16) & 0xFF, ag = (a >>> 8) & 0xFF, ab = a & 0xFF;
        int br = (b >>> 16) & 0xFF, bg = (b >>> 8) & 0xFF, bb = b & 0xFF;
        int r = Math.round(ar + (br - ar) * c);
        int g = Math.round(ag + (bg - ag) * c);
        int bl = Math.round(ab + (bb - ab) * c);
        return 0xFF000000 | (r << 16) | (g << 8) | bl;
    }
}
