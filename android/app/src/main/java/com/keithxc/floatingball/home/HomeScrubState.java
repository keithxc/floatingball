package com.keithxc.floatingball.home;

/**
 * Pure full-list wave-scrubber state machine aligned with FloatingBall's full-list scrub contract:
 * scrubbing highlights and scrolls inside the full list, release stays in the full list with the
 * landed app highlighted, manual scroll clears stale highlight once moved past threshold, and
 * cancelling restores the pre-scrub scroll position.
 */
final class HomeScrubState {
    static final class UpdateResult {
        final boolean startedScrub;
        final boolean cancelled;
        final boolean selectionChanged;
        final boolean preferSectionTop;
        final int targetSelectedIndex;
        final char railHighlightLetter;

        UpdateResult(
            boolean startedScrub, boolean cancelled, boolean selectionChanged,
            boolean preferSectionTop, int targetSelectedIndex, char railHighlightLetter
        ) {
            this.startedScrub = startedScrub;
            this.cancelled = cancelled;
            this.selectionChanged = selectionChanged;
            this.preferSectionTop = preferSectionTop;
            this.targetSelectedIndex = targetSelectedIndex;
            this.railHighlightLetter = railHighlightLetter;
        }
    }

    static final class ReleaseResult {
        final int targetSelectedIndex;
        final char railHighlightLetter;
        final boolean preferSectionTop;

        ReleaseResult(int targetSelectedIndex, char railHighlightLetter, boolean preferSectionTop) {
            this.targetSelectedIndex = targetSelectedIndex;
            this.railHighlightLetter = railHighlightLetter;
            this.preferSectionTop = preferSectionTop;
        }
    }

    static final class CancelResult {
        final boolean restoreScroll;
        final int restoreScrollY;

        CancelResult(boolean restoreScroll, int restoreScrollY) {
            this.restoreScroll = restoreScroll;
            this.restoreScrollY = restoreScrollY;
        }
    }

    private boolean scrubbing;
    private boolean locked;
    private boolean cancelled;
    private boolean scrubSelected;
    private char scrubLetter;
    private char landedLetter;
    private int activeBucketCount;
    private int activeBucketAppIndex;
    private int landedBucketCount;
    private int preScrubScrollY;
    private int landedScrollY;

    boolean isScrubbing() { return scrubbing; }
    boolean isLocked() { return locked; }
    boolean isCancelled() { return cancelled; }
    boolean isScrubSelected() { return scrubSelected; }
    char scrubLetter() { return scrubLetter; }
    char landedLetter() { return landedLetter; }
    int activeBucketCount() { return activeBucketCount; }
    int activeBucketAppIndex() { return activeBucketAppIndex; }
    int landedBucketCount() { return landedBucketCount; }
    int preScrubScrollY() { return preScrubScrollY; }
    int landedScrollY() { return landedScrollY; }

    UpdateResult onUpdate(
        char letter, int bucketCount, int appIndex, boolean lockedLetter, boolean nowCancelled,
        int currentScrollY, int resolvedItemIndex, int currentSelectedIndex
    ) {
        boolean started = !scrubbing;
        if (started) {
            scrubbing = true;
            cancelled = false;
            preScrubScrollY = Math.max(0, currentScrollY);
        }
        locked = !nowCancelled && lockedLetter;
        if (nowCancelled) {
            cancelled = true;
            scrubSelected = false;
            landedLetter = 0;
            landedBucketCount = 0;
            return new UpdateResult(started, true, currentSelectedIndex >= 0, false, -1, (char) 0);
        }
        boolean wasCancelled = cancelled;
        boolean sectionChanged = started || wasCancelled || scrubLetter != letter;
        boolean appChanged = sectionChanged || currentSelectedIndex != resolvedItemIndex;
        cancelled = false;
        scrubLetter = letter;
        activeBucketCount = Math.max(0, bucketCount);
        activeBucketAppIndex = Math.max(0, appIndex);
        scrubSelected = resolvedItemIndex >= 0;
        landedLetter = letter;
        landedBucketCount = activeBucketCount;
        return new UpdateResult(
            started, false, appChanged, sectionChanged || appIndex == 0,
            resolvedItemIndex, letter
        );
    }

    ReleaseResult onRelease(
        char letter, int bucketCount, int appIndex, boolean quickTap, int resolvedItemIndex
    ) {
        boolean sectionChanged = !scrubbing || cancelled || scrubLetter != letter;
        scrubbing = false;
        locked = false;
        cancelled = false;
        scrubLetter = 0;
        scrubSelected = resolvedItemIndex >= 0;
        landedLetter = scrubSelected ? letter : 0;
        landedBucketCount = Math.max(0, bucketCount);
        activeBucketCount = landedBucketCount;
        activeBucketAppIndex = Math.max(0, appIndex);
        return new ReleaseResult(
            resolvedItemIndex,
            letter,
            quickTap || sectionChanged || appIndex == 0
        );
    }

    void recordLandedScrollY(int targetScrollY) {
        landedScrollY = Math.max(0, targetScrollY);
    }

    CancelResult onCancel() {
        boolean wasScrubbing = scrubbing;
        int restoreY = preScrubScrollY;
        clear();
        return new CancelResult(wasScrubbing, restoreY);
    }

    boolean onManualScroll(int scrollY, int clearThresholdPx) {
        if (!scrubSelected || scrubbing) return false;
        if (Math.abs(scrollY - landedScrollY) < clearThresholdPx) return false;
        clearSelectionOnly();
        return true;
    }

    void clearSelectionOnly() {
        scrubSelected = false;
        landedLetter = 0;
        landedBucketCount = 0;
    }

    void clear() {
        scrubbing = false;
        locked = false;
        cancelled = false;
        scrubSelected = false;
        scrubLetter = 0;
        landedLetter = 0;
        activeBucketCount = 0;
        activeBucketAppIndex = 0;
        landedBucketCount = 0;
        preScrubScrollY = 0;
        landedScrollY = 0;
    }
}
