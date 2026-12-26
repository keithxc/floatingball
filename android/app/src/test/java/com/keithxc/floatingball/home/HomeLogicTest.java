package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import android.view.KeyEvent;
import org.junit.Test;

public class HomeLogicTest {
    @Test public void deletionRemovesWholeCodePointsAndStopsAtEmpty() {
        String query = "a😀中🚀";
        String[] expected = {"a😀中", "a😀", "a", "", ""};
        for (String next : expected) {
            query = HomeLogic.deleteLastCodePoint(query);
            assertEquals(next, query);
        }
    }

    @Test public void titleEllipsisNeverSplitsSupplementaryCharacters() {
        assertEquals("😀😀…", HomeLogic.truncateTitle("😀😀😀😀", 3));
        assertEquals("😀中", HomeLogic.truncateTitle("😀中", 3));
    }

    @Test public void arrowMovementUsesGridOnlyForPinnedItemsAndClampsAtEdges() {
        assertEquals(4, HomeLogic.moveSelection(0, 10, 5, KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(8, HomeLogic.moveSelection(4, 10, 5, KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(6, HomeLogic.moveSelection(5, 10, 5, KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(0, HomeLogic.moveSelection(2, 10, 5, KeyEvent.KEYCODE_DPAD_UP));
        assertEquals(1, HomeLogic.moveSelection(0, 10, 0, KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(0, HomeLogic.moveSelection(0, 10, 0, KeyEvent.KEYCODE_DPAD_UP));
        assertEquals(0, HomeLogic.moveSelection(0, 10, 5, KeyEvent.KEYCODE_DPAD_LEFT));
        assertEquals(9, HomeLogic.moveSelection(9, 10, 5, KeyEvent.KEYCODE_DPAD_RIGHT));
        assertEquals(0, HomeLogic.moveSelection(100, 0, 0, KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(0, HomeLogic.moveSelection(0, 1, 0, KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(3, HomeLogic.moveSelection(3, 10, 0, KeyEvent.KEYCODE_ENTER));
    }

    @Test public void railHasNoSelectionWithoutBucketsOrApps() {
        assertEquals(-1, HomeLogic.railBucket(0, 800, 0));
        assertEquals(-1, HomeLogic.railApp(0, 800, 0, 10));
        assertEquals(-1, HomeLogic.railApp(0, 800, 26, 0));
        assertEquals(-1, HomeLogic.fineApp(0, 1000, 0));
    }

    @Test public void railBoundaryCoordinatesStayWithinValidIndicesIncludingShortRails() {
        for (float height : new float[] {0, 0.5f, 1, 24, 50, 100, 172, 800, 2400}) {
            for (int buckets : new int[] {1, 2, 26, 28}) {
                assertEquals(0, HomeLogic.railBucket(-10000, height, buckets));
                assertEquals(buckets - 1, HomeLogic.railBucket(height + 10000, height, buckets));
                if (height > 0) {
                    assertEquals(buckets - 1, HomeLogic.railBucket(height, height, buckets));
                    assertEquals(1999, HomeLogic.railApp(height, height, buckets, 2000));
                    float trackBottom = HomeLogic.railPadding(height) + HomeLogic.railHeight(height);
                    assertTrue(trackBottom <= height);
                    assertEquals(buckets - 1, HomeLogic.railBucket(trackBottom, height, buckets));
                    assertEquals(1999, HomeLogic.railApp(trackBottom, height, buckets, 2000));
                }
                for (float y = -50; y <= height + 50; y += 3.25f) {
                    int b = HomeLogic.railBucket(y, height, buckets);
                    int a = HomeLogic.railApp(y, height, buckets, 17);
                    assertTrue(b >= 0 && b < buckets);
                    assertTrue(a >= 0 && a < 17);
                }
            }
        }
    }

    @Test public void railMapsEveryBucketAndAppInOrderUsingSameDrawingTrack() {
        float height = 852;
        float slot = HomeLogic.railHeight(height) / 26;
        float padding = HomeLogic.railPadding(height);
        for (int b = 0; b < 26; b++) {
            for (int a = 0; a < 5; a++) {
                float y = padding + (b + (a + 0.5f) / 5) * slot;
                assertEquals(b, HomeLogic.railBucket(y, height, 26));
                assertEquals(a, HomeLogic.railApp(y, height, 26, 5));
            }
        }
    }

    @Test public void fineScrubClampsWithoutOverflowAndKeepsComfortableStep() {
        assertEquals(2, HomeLogic.fineApp(2, 0, 10));
        assertEquals(3, HomeLogic.fineApp(2, 96, 10));
        assertEquals(1, HomeLogic.fineApp(2, -96, 10));
        assertEquals(9, HomeLogic.fineApp(2, Float.MAX_VALUE, 10));
        assertEquals(0, HomeLogic.fineApp(2, -Float.MAX_VALUE, 10));
        assertEquals(0, HomeLogic.fineApp(0, 960, 1));
    }

    @Test public void railCancelZoneTriggersOneHandedLeftOrVerticalExit() {
        assertFalse(HomeLogic.isRailCancelZone(1380, 600, 1440, 1600));
        assertFalse(HomeLogic.isRailCancelZone(900, 600, 1440, 1600));
        assertTrue(HomeLogic.isRailCancelZone(600, 600, 1440, 1600));
        assertTrue(HomeLogic.isRailCancelZone(1380, -30, 1440, 1600));
        assertTrue(HomeLogic.isRailCancelZone(1380, 1630, 1440, 1600));
        assertFalse(HomeLogic.isRailCancelZone(0, 0, 0, 0));
        // Symmetric left-edge rail cancel zone (pulling past right side of center)
        assertFalse(HomeLogic.isRailCancelZone(60, 600, 1440, 1600, true));
        assertFalse(HomeLogic.isRailCancelZone(540, 600, 1440, 1600, true));
        assertTrue(HomeLogic.isRailCancelZone(840, 600, 1440, 1600, true));
        assertTrue(HomeLogic.isRailCancelZone(60, -30, 1440, 1600, true));
    }

    @Test public void sectionScrollTargetFramesHeaderWhenItemFitsAndUpperThirdWhenDeepInBucket() {
        // Small bucket: preferSectionTop anchors right above header (headerTop - headerSlack).
        assertEquals(1192, HomeLogic.sectionScrollTarget(
            0, 900, 4000, 1200, 1260, 1380, true, 64, 8, 280
        ));
        // Deep inside a large bucket: item won't fit with header at top -> frame item in upper third.
        assertEquals(2120, HomeLogic.sectionScrollTarget(
            0, 900, 4000, 1200, 2400, 2520, true, 64, 8, 280
        ));
        // Short viewport clamps upperThird offset to viewportHeight / 3 (< upperThirdMax).
        assertEquals(2250, HomeLogic.sectionScrollTarget(
            0, 450, 4000, 1200, 2400, 2520, true, 64, 8, 280
        ));
        // Clamps cleanly at bottom and handles non-scrollable lists.
        assertEquals(4000, HomeLogic.sectionScrollTarget(
            0, 900, 4000, 4300, 4360, 4480, true, 64, 8, 280
        ));
        assertEquals(0, HomeLogic.sectionScrollTarget(
            0, 900, 0, 200, 260, 380, true, 64, 8, 280
        ));
        assertEquals(0, HomeLogic.sectionScrollTarget(
            100, 0, 4000, 1200, 1260, 1380, true, 64, 8, 280
        ));
    }

    @Test public void sectionScrollTargetKeepsVisibleItemStableAndPullsHeaderOnUpwardReturn() {
        // Item already comfortably in view (currentScrollY=1200, viewport=[1200, 2100]): no jump.
        assertEquals(1200, HomeLogic.sectionScrollTarget(
            1200, 900, 4000, 1200, 1500, 1620, false, 64, 8, 280
        ));
        // Stepping down below viewport bottom: scrolls just enough for bottom + margin.
        assertEquals(1444, HomeLogic.sectionScrollTarget(
            1200, 900, 4000, 1200, 2160, 2280, false, 64, 8, 280
        ));
        // Stepping back up toward top of bucket pulls section header back into view when it fits.
        assertEquals(1192, HomeLogic.sectionScrollTarget(
            1600, 900, 4000, 1200, 1260, 1380, false, 64, 8, 280
        ));
        // Header-only fallback when no item is resolved.
        assertEquals(1192, HomeLogic.sectionScrollTarget(
            0, 900, 4000, 1200, -1, -1, false, 64, 8, 280
        ));
    }

    @Test public void sectionForScrollTracksVisibleSectionAndClearsAtTopWithoutScrubSelection() {
        char[] letters = {'★', '#', 'A', 'M', 'Z'};
        int[] tops = {0, 360, 520, 1800, 3400};

        assertEquals(0, HomeLogic.sectionForScroll(0, letters, tops, 48, false));
        assertEquals(0, HomeLogic.sectionForScroll(4, letters, tops, 48, false));
        assertEquals('★', HomeLogic.sectionForScroll(0, letters, tops, 48, true));
        assertEquals('★', HomeLogic.sectionForScroll(50, letters, tops, 48, false));
        assertEquals('#', HomeLogic.sectionForScroll(320, letters, tops, 48, false));
        assertEquals('A', HomeLogic.sectionForScroll(600, letters, tops, 48, false));
        assertEquals('M', HomeLogic.sectionForScroll(1760, letters, tops, 48, false));
        assertEquals('M', HomeLogic.sectionForScroll(2500, letters, tops, 48, false));
        assertEquals('Z', HomeLogic.sectionForScroll(3600, letters, tops, 48, false));
        assertEquals(0, HomeLogic.sectionForScroll(500, new char[0], new int[0], 48, true));
    }

    @Test public void canFlankTopCutoutAcceptsNarrowCenteredPunchHoleOnly() {
        // S24 Ultra centered punch hole (1440px wide, 68px hole at center).
        assertTrue(HomeLogic.canFlankTopCutout(686, 754, 128, 1440));
        // Wide notch (> 25% of width) should keep header below cutout.
        assertFalse(HomeLogic.canFlankTopCutout(450, 990, 128, 1440));
        // Left-corner punch hole should not flank under left clock.
        assertFalse(HomeLogic.canFlankTopCutout(40, 110, 128, 1440));
        // Empty or invalid bounds.
        assertFalse(HomeLogic.canFlankTopCutout(0, 0, 0, 1440));
        assertFalse(HomeLogic.canFlankTopCutout(686, 754, 128, 0));
    }
}
