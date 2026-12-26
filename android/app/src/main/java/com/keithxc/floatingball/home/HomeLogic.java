package com.keithxc.floatingball.home;

import android.view.KeyEvent;

/** Shared pure decisions for Home keyboard navigation and the A-Z wave rail. */
final class HomeLogic {
    private HomeLogic() {}

    static String deleteLastCodePoint(String query) {
        return query.isEmpty() ? query : query.substring(0, query.offsetByCodePoints(query.length(), -1));
    }

    static int moveSelection(int selected, int count, int pinnedCount, int key) {
        if (count == 0) return 0;
        selected = clamp(selected, 0, count - 1);
        int step = selected < pinnedCount ? 4 : 1;
        if (key == KeyEvent.KEYCODE_DPAD_LEFT) selected--;
        else if (key == KeyEvent.KEYCODE_DPAD_RIGHT) selected++;
        else if (key == KeyEvent.KEYCODE_DPAD_UP) selected -= step;
        else if (key == KeyEvent.KEYCODE_DPAD_DOWN) selected += step;
        return clamp(selected, 0, count - 1);
    }

    static float railPadding(float height) { return Math.min(26f, Math.max(0f, height / 4f)); }
    static float railHeight(float height) {
        return height > 0f ? height - 2f * railPadding(height) : 1f;
    }

    static int railBucket(float y, float height, int count) {
        if (count <= 0) return -1;
        float usable = railHeight(height);
        float relative = Math.max(0f, Math.min(usable, y - railPadding(height)));
        return clamp((int) (relative / (usable / count)), 0, count - 1);
    }

    static int railApp(float y, float height, int bucketCount, int appCount) {
        if (appCount <= 0 || bucketCount <= 0) return -1;
        float usable = railHeight(height);
        if (y >= railPadding(height) + usable) return appCount - 1;
        float relative = Math.max(0f, Math.min(usable, y - railPadding(height)));
        float slot = usable / bucketCount;
        int bucket = railBucket(y, height, bucketCount);
        float fraction = Math.max(0f, Math.min(1f, (relative - bucket * slot) / slot));
        return clamp((int) (fraction * appCount), 0, appCount - 1);
    }

    static int fineApp(int anchor, float deltaY, int count) {
        if (count <= 0) return -1;
        return (int) Math.max(0L, Math.min(count - 1L, (long) anchor + Math.round(deltaY / 96f)));
    }

    /** One-handed cancel zone: slide past center-opposite side or off top/bottom rail boundary. */
    static boolean isRailCancelZone(float x, float y, float width, float height) {
        return isRailCancelZone(x, y, width, height, false);
    }

    static boolean isRailCancelZone(float x, float y, float width, float height, boolean leftRail) {
        if (width <= 0f || height <= 0f) return false;
        float mirroredX = leftRail ? (width - x) : x;
        return mirroredX < width * 0.45f || y < -24f || y > height + 24f;
    }

    static String truncateTitle(String title, int maxCodePoints) {
        if (title.codePointCount(0, title.length()) <= maxCodePoints) return title;
        return title.substring(0, title.offsetByCodePoints(0, maxCodePoints - 1)) + "…";
    }

    /**
     * Computes target scrollY inside the full app list for a section header and selected item,
     * framing the section header at top when the item fits in one screenful or keeping the item
     * comfortably framed inside the viewport otherwise.
     */
    static int sectionScrollTarget(
        int currentScrollY, int viewportHeight, int maxScrollY,
        int headerTop, int itemTop, int itemBottom,
        boolean preferSectionTop, int margin, int headerSlack, int upperThirdMax
    ) {
        int clampedMax = Math.max(0, maxScrollY);
        if (clampedMax == 0 || viewportHeight <= 0) return 0;
        int effectiveCur = clamp(currentScrollY, 0, clampedMax);
        int desired = effectiveCur;

        if (headerTop >= 0 && preferSectionTop) {
            int sectionTop = clamp(Math.max(0, headerTop - headerSlack), 0, clampedMax);
            if (itemTop < 0) {
                desired = sectionTop;
            } else if (itemTop >= sectionTop && itemBottom + margin <= sectionTop + viewportHeight) {
                desired = sectionTop;
            } else {
                int upperOffset = Math.min(viewportHeight / 3, upperThirdMax);
                desired = clamp(itemTop - upperOffset, 0, clampedMax);
            }
        } else if (itemTop >= 0) {
            if (itemTop - margin < effectiveCur) {
                desired = Math.max(0, itemTop - margin);
                if (headerTop >= 0) {
                    int headerAnchor = Math.max(0, headerTop - headerSlack);
                    if (headerTop <= itemTop && (itemBottom + margin - headerAnchor) <= viewportHeight) {
                        desired = Math.min(desired, headerAnchor);
                    }
                }
            } else if (itemBottom + margin > effectiveCur + viewportHeight) {
                desired = Math.min(clampedMax, itemBottom + margin - viewportHeight);
            }
            desired = clamp(desired, 0, clampedMax);
        } else if (headerTop >= 0) {
            desired = clamp(Math.max(0, headerTop - headerSlack), 0, clampedMax);
        }
        return clamp(desired, 0, clampedMax);
    }

    /** Maps current full-list scrollY to the active rail letter, or 0 at top with no scrub selection. */
    static char sectionForScroll(
        int scrollY, char[] sectionLetters, int[] sectionTops, int leadPx, boolean hasScrubSelection
    ) {
        if (sectionLetters == null || sectionTops == null || sectionLetters.length == 0) return 0;
        int count = Math.min(sectionLetters.length, sectionTops.length);
        if (count == 0) return 0;
        if (scrollY <= 4 && !hasScrubSelection) return 0;
        char current = 0;
        for (int i = 0; i < count; i++) {
            if (sectionTops[i] <= scrollY + leadPx) {
                current = sectionLetters[i];
            } else {
                break;
            }
        }
        return current != 0 ? current : sectionLetters[0];
    }

    /**
     * Returns true when a top display cutout is a narrow, horizontally centered punch-hole
     * so the launcher header's left clock and right chips can cleanly flank it.
     */
    static boolean canFlankTopCutout(int holeLeft, int holeRight, int holeBottom, int screenW) {
        if (screenW <= 0 || holeBottom <= 0) return false;
        int holeW = holeRight - holeLeft;
        if (holeW <= 0 || holeW > screenW / 4) return false;
        int holeCenter = (holeLeft + holeRight) / 2;
        return Math.abs(holeCenter - screenW / 2) <= screenW / 10;
    }

    private static int clamp(int n, int low, int high) { return Math.max(low, Math.min(high, n)); }
}
