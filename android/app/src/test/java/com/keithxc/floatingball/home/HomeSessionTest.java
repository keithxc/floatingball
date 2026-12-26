package com.keithxc.floatingball.home;

import org.junit.Test;
import static org.junit.Assert.*;

public class HomeSessionTest {
    @Test public void searchRequiresCompletedEmptyRenderOfExactCurrentQuery() {
        HomeSession s = new HomeSession();
        assertFalse(s.canSearch("browser"));
        s.rendered("browser", false, true);
        assertFalse(s.canSearch("browser"));
        s.rendered("browser", true, false);
        assertFalse(s.canSearch("browser"));
        s.rendered("browser", true, true);
        assertTrue(s.canSearch("browser"));
        assertFalse(s.canSearch("browser2"));
        s.beginLoad();
        assertFalse(s.canSearch("browser"));
        s.rendered("", true, true);
        assertFalse(s.canSearch(""));
    }

    @Test public void focusAndTopResumeMustBothBePresentRegardlessOfOrder() {
        HomeSession s = new HomeSession();
        assertFalse(s.active(false, false));
        assertFalse(s.active(true, false));
        assertFalse(s.active(false, true));
        assertTrue(s.active(true, true));
        // A failed external launch changes neither lifecycle flag.
        assertTrue(s.active(true, true));
        s.destroy();
        assertFalse(s.active(true, true));
    }

    @Test public void reloadAndDestroyRevokeAlreadyQueuedLoadResults() {
        HomeSession s = new HomeSession();
        long first = s.beginLoad();
        assertTrue(s.accepts(first));
        long next = s.beginLoad();
        assertFalse(s.accepts(first));
        assertTrue(s.accepts(next));
        s.rendered("term", true, true);
        s.destroy();
        assertFalse(s.accepts(next));
        assertFalse(s.canSearch("term"));
        assertFalse(s.accepts(s.beginLoad()));
    }

    @Test public void scrubPointerNeverTransfersToRemainingFinger() {
        ScrubPointer p = new ScrubPointer();
        p.begin(12);
        assertEquals(12, p.id());
        assertFalse(p.ends(44));
        assertTrue(p.ends(12));
        p.reset();
        assertFalse(p.ends(12));
        p.begin(44);
        assertFalse(p.ends(12));
        assertTrue(p.ends(44));
    }
}
