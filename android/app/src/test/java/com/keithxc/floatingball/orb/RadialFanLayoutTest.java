package com.keithxc.floatingball.orb;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import java.util.ArrayList;
import java.util.List;
import org.junit.Test;

public class RadialFanLayoutTest {
    private static List<RadialFanLayout.SlotSpec> outerApps(int count) {
        List<RadialFanLayout.SlotSpec> list = new ArrayList<>();
        for (int i = 0; i < count; i++) {
            int ring = i < RadialFanLayout.RING1_CAPACITY
                ? RadialFanLayout.RING_OUTER : RadialFanLayout.RING_OUTER_2;
            list.add(new RadialFanLayout.SlotSpec(ring, "app:pkg." + i, "App" + i, 0xFF7CC8FF, "pkg." + i));
        }
        return list;
    }

    @Test public void rightEdgeFansLeftwardWithSixInnerAndNineRing1Apps() {
        RadialFanLayout.LayoutResult layout = RadialFanLayout.compute(
            1360f, 1500f, 1440f, 3120f, 120f, 120f, 3.75f, false,
            RadialFanLayout.defaultInnerSpecs(), outerApps(9)
        );
        assertTrue(layout.hasOuterRing);
        assertFalse(layout.hasOuter2Ring);
        assertEquals(15, layout.slots.size()); // 6 inner + 9 Ring 1
        for (int i = 0; i < 6; i++) {
            RadialFanLayout.PlacedSlot s = layout.slots.get(i);
            assertEquals(RadialFanLayout.RING_INNER, s.spec.ring);
            assertTrue("Expected slot left of anchor", s.cx < 1360f);
            if (i > 0) assertTrue("Expected top-to-bottom order", s.cy > layout.slots.get(i - 1).cy);
        }
        for (int i = 7; i < 15; i++) {
            assertEquals(RadialFanLayout.RING_OUTER, layout.slots.get(i).spec.ring);
            assertTrue(layout.slots.get(i).cy > layout.slots.get(i - 1).cy);
        }
    }

    @Test public void expandsToThreeConcentricRingsAndCapsAtTwentyOuterApps() {
        RadialFanLayout.LayoutResult layout = RadialFanLayout.compute(
            75f, 1500f, 1440f, 3120f, 120f, 120f, 3.75f, true,
            RadialFanLayout.defaultInnerSpecs(), outerApps(28)
        );
        assertTrue(layout.hasOuterRing);
        assertTrue(layout.hasOuter2Ring);
        assertEquals(26, layout.slots.size()); // 6 inner + 9 Ring 1 + 11 Ring 2
        int ring2Count = 0;
        for (RadialFanLayout.PlacedSlot s : layout.slots) {
            assertTrue("Expected slot right of anchor", s.cx > 75f);
            if (s.spec.ring == RadialFanLayout.RING_OUTER_2) ring2Count++;
        }
        assertEquals(11, ring2Count);
    }

    @Test public void cornerPositionClampsAllThreeRingsInsideSafeBounds() {
        float w = 1080f, h = 2400f, top = 110f, bottom = 120f;
        RadialFanLayout.LayoutResult topRight = RadialFanLayout.compute(
            1020f, 160f, w, h, top, bottom, 3.0f, false,
            RadialFanLayout.defaultInnerSpecs(), outerApps(20)
        );
        for (RadialFanLayout.PlacedSlot s : topRight.slots) {
            assertTrue("Left clipped: " + (s.cx - s.radius), s.cx - s.radius >= 0f);
            assertTrue("Right clipped: " + (s.cx + s.radius), s.cx + s.radius <= w);
            assertTrue("Top clipped: " + (s.cy - s.radius), s.cy - s.radius >= top);
            assertTrue("Bottom clipped: " + (s.cy + s.radius), s.cy + s.radius <= h - bottom);
        }
    }

    @Test public void hitTestCoversDeadzoneDirectSlotsAndAllThreeFlickRings() {
        RadialFanLayout.LayoutResult layout = RadialFanLayout.compute(
            1360f, 1500f, 1440f, 3120f, 120f, 120f, 3.75f, false,
            RadialFanLayout.defaultInnerSpecs(), outerApps(16)
        );
        assertEquals(RadialFanLayout.HIT_CENTER_CANCEL, RadialFanLayout.hitTest(layout, 1356f, 1502f, true));
        RadialFanLayout.PlacedSlot inner2 = layout.slots.get(2);
        assertEquals(2, RadialFanLayout.hitTest(layout, inner2.cx, inner2.cy, false));
        RadialFanLayout.PlacedSlot ring1Mid = layout.slots.get(10);
        assertEquals(10, RadialFanLayout.hitTest(layout, ring1Mid.cx, ring1Mid.cy, true));
        RadialFanLayout.PlacedSlot ring2Slot = layout.slots.get(18);
        assertEquals(18, RadialFanLayout.hitTest(layout, ring2Slot.cx, ring2Slot.cy, true));
        assertEquals(RadialFanLayout.HIT_OUTSIDE, RadialFanLayout.hitTest(layout, 50f, 200f, true));
    }

    @Test public void worksCleanlyWithZeroOuterApps() {
        RadialFanLayout.LayoutResult layout = RadialFanLayout.compute(
            1360f, 1500f, 1440f, 3120f, 120f, 120f, 3.75f, false,
            RadialFanLayout.defaultInnerSpecs(), new ArrayList<>()
        );
        assertFalse(layout.hasOuterRing);
        assertFalse(layout.hasOuter2Ring);
        assertEquals(6, layout.slots.size());
    }
}
