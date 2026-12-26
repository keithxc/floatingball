package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import org.junit.Test;

/**
 * Verifies FloatingBall's full-list wave scrub contract (aligned with FloatingBall's LauncherScrubContractTest):
 * - scrubbing highlights in place without entering a single-letter filter mode
 * - releasing keeps landed app highlighted inside the full scrollable list
 * - manual scrolling UP or DOWN past threshold clears stale scrub highlight
 * - quick-tapping any letter (including ★) prefers framing section top
 * - cancelling restores the pre-scrub scroll position and clears highlight
 */
public class HomeScrubStateTest {
    @Test public void slideReleaseKeepsLandedSelectionUntilManualScrollClearsIt() {
        HomeScrubState state = new HomeScrubState();

        // 1. Start scrubbing from scrollY=220 toward 'M' index 1 (resolved item 27)
        HomeScrubState.UpdateResult start = state.onUpdate('M', 4, 1, false, false, 220, 27, 0);
        assertTrue(start.startedScrub);
        assertFalse(start.cancelled);
        assertTrue(start.selectionChanged);
        assertTrue(start.preferSectionTop);
        assertEquals(27, start.targetSelectedIndex);
        assertEquals('M', start.railHighlightLetter);
        assertEquals(220, state.preScrubScrollY());
        assertTrue(state.isScrubbing());

        // 2. Step within same letter bucket 'M' to index 2 (resolved item 28): keep scroll gentle
        HomeScrubState.UpdateResult step = state.onUpdate('M', 4, 2, true, false, 1400, 28, 27);
        assertFalse(step.startedScrub);
        assertTrue(step.selectionChanged);
        assertFalse(step.preferSectionTop);
        assertEquals(28, step.targetSelectedIndex);
        assertTrue(state.isLocked());

        // 3. Release finger: stays in full list with landed app highlighted
        HomeScrubState.ReleaseResult rel = state.onRelease('M', 4, 2, false, 28);
        assertFalse(state.isScrubbing());
        assertFalse(state.isLocked());
        assertTrue(state.isScrubSelected());
        assertEquals('M', state.landedLetter());
        assertEquals(28, rel.targetSelectedIndex);
        assertEquals('M', rel.railHighlightLetter);
        assertFalse(rel.preferSectionTop);
        state.recordLandedScrollY(1520);

        // 4. Tiny jitter within threshold does not clear landed highlight
        assertFalse(state.onManualScroll(1540, 36));
        assertTrue(state.isScrubSelected());

        // 5. Scrolling UP freely above landed letter clears stale scrub highlight
        assertTrue(state.onManualScroll(1320, 36));
        assertFalse(state.isScrubSelected());
        assertEquals(0, state.landedLetter());

        // 6. Subsequent manual scrolls are harmless no-ops
        assertFalse(state.onManualScroll(1900, 36));
    }

    @Test public void quickTapOnLetterOrPinnedPrefersSectionTopAndRemainsScrollable() {
        HomeScrubState state = new HomeScrubState();

        // Quick-tap 'R'
        state.onUpdate('R', 5, 2, false, false, 0, 42, 0);
        HomeScrubState.ReleaseResult tapR = state.onRelease('R', 5, 0, true, 40);
        assertTrue(tapR.preferSectionTop);
        assertEquals(40, tapR.targetSelectedIndex);
        assertEquals('R', tapR.railHighlightLetter);
        assertTrue(state.isScrubSelected());
        state.recordLandedScrollY(2300);

        // Manual scroll DOWN immediately clears highlight
        assertTrue(state.onManualScroll(2420, 36));
        assertFalse(state.isScrubSelected());

        // Quick-tap '★' jumps to top pinned section rather than cancelling
        state.onUpdate(AppIndex.SECTION_PINNED, 8, 0, false, false, 2420, 0, -1);
        HomeScrubState.ReleaseResult tapStar = state.onRelease(AppIndex.SECTION_PINNED, 8, 0, true, 0);
        assertTrue(tapStar.preferSectionTop);
        assertEquals(0, tapStar.targetSelectedIndex);
        assertEquals(AppIndex.SECTION_PINNED, tapStar.railHighlightLetter);
        assertTrue(state.isScrubSelected());
    }

    @Test public void cancelZoneClearsHighlightRecoversOnReentryAndRestoresPreScrubScrollOnRelease() {
        HomeScrubState state = new HomeScrubState();

        // Start scrubbing while already scrolled at y=1840
        state.onUpdate('C', 3, 0, false, false, 1840, 6, -1);

        // Slide into cancel zone: highlight clears, rail clears
        HomeScrubState.UpdateResult cancelMove = state.onUpdate('C', 3, 0, false, true, 500, -1, 6);
        assertTrue(cancelMove.cancelled);
        assertEquals(-1, cancelMove.targetSelectedIndex);
        assertEquals(0, cancelMove.railHighlightLetter);
        assertFalse(state.isScrubSelected());
        assertTrue(state.isCancelled());

        // Slide back out of cancel zone onto same letter 'C': section re-triggers cleanly
        HomeScrubState.UpdateResult reenter = state.onUpdate('C', 3, 0, false, false, 500, 6, -1);
        assertFalse(reenter.cancelled);
        assertTrue(reenter.selectionChanged);
        assertTrue(reenter.preferSectionTop);
        assertEquals(6, reenter.targetSelectedIndex);
        assertEquals('C', reenter.railHighlightLetter);

        // Slide back into cancel zone and release: restores exact pre-scrub scrollY=1840
        state.onUpdate('C', 3, 0, false, true, 500, -1, 6);
        HomeScrubState.CancelResult cancelled = state.onCancel();
        assertTrue(cancelled.restoreScroll);
        assertEquals(1840, cancelled.restoreScrollY);
        assertFalse(state.isScrubbing());
        assertFalse(state.isScrubSelected());
        assertEquals(0, state.landedLetter());

        // Cancelling when not scrubbing does not hijack scroll position
        HomeScrubState.CancelResult idleCancel = state.onCancel();
        assertFalse(idleCancel.restoreScroll);
    }
}
