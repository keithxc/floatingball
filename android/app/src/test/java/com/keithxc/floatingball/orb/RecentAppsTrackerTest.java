package com.keithxc.floatingball.orb;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

import java.util.Arrays;
import java.util.List;
import org.junit.Test;

public class RecentAppsTrackerTest {
    private static final String SELF = "com.keithxc.floatingball";

    @Test public void mruExcludesCurrentForegroundAndTracksLastApp() {
        RecentAppsTracker.MruStack stack = new RecentAppsTracker.MruStack(10);
        stack.recordForeground("com.android.chrome", SELF);
        stack.recordForeground("com.tencent.mm", SELF);
        stack.recordForeground("com.keithxc.meho", SELF);

        assertEquals("com.keithxc.meho", stack.getCurrentForeground());
        assertEquals("com.tencent.mm", stack.getLastApp());
        assertEquals(Arrays.asList("com.tencent.mm", "com.android.chrome"), stack.getSwitchTargets(5));
    }

    @Test public void returningToSelfLauncherExposesMostRecentExternalAppFirst() {
        RecentAppsTracker.MruStack stack = new RecentAppsTracker.MruStack(10);
        stack.recordForeground("com.android.chrome", SELF);
        stack.recordForeground("com.keithxc.meho", SELF);
        stack.recordForeground(SELF, SELF);

        assertNull(stack.getCurrentForeground());
        assertEquals("com.keithxc.meho", stack.getLastApp());
        assertEquals(Arrays.asList("com.keithxc.meho", "com.android.chrome"), stack.getSwitchTargets(5));
    }

    @Test public void transientSystemPackagesDoNotClobberForegroundOrPolluteList() {
        RecentAppsTracker.MruStack stack = new RecentAppsTracker.MruStack(10);
        stack.recordForeground("com.android.chrome", SELF);
        stack.recordForeground("com.android.systemui", SELF);
        stack.recordForeground("com.google.android.inputmethod.latin", SELF);
        stack.recordForeground("com.samsung.android.honeyboard", SELF);

        assertEquals("com.android.chrome", stack.getCurrentForeground());
        assertTrueEmpty(stack.getSwitchTargets(5));
    }

    @Test public void seedBackfillDeduplicatesAndRespectsRecencyPriority() {
        RecentAppsTracker.MruStack stack = new RecentAppsTracker.MruStack(4);
        stack.recordForeground("com.keithxc.meho", SELF);
        stack.seedBackfill(Arrays.asList(
            "com.keithxc.meho",
            "com.android.systemui",
            "com.android.chrome",
            "org.telegram.messenger",
            "com.android.settings",
            "com.extra.overflow"
        ), SELF);

        assertEquals(
            Arrays.asList("com.android.chrome", "org.telegram.messenger", "com.android.settings"),
            stack.getSwitchTargets(5)
        );
    }

    private static void assertTrueEmpty(List<String> list) {
        assertEquals(0, list.size());
    }
}
