package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import org.junit.Test;

public class Spring1DTest {
    @Test public void underdampedSpringOvershootsAndSettlesAtTarget() {
        Spring1D spring = new Spring1D(0f, 500f, 22f);
        spring.velocity = 3.2f;
        spring.target = 1f;
        float peak = 0f;
        boolean moving = true;
        int steps = 0;
        while (moving && steps < 400) {
            moving = spring.step(0.008f, 0.003f, 0.015f);
            peak = Math.max(peak, spring.value);
            steps++;
        }
        assertFalse("Spring must converge within 400 frames", moving);
        assertEquals(1f, spring.value, 0.001f);
        assertEquals(0f, spring.velocity, 0.001f);
        assertTrue("Underdamped elastic spring should gently overshoot > 1.0", peak > 1.02f);
    }

    @Test public void criticallyDampedScrollSpringSettlesSmoothlyWithoutOvershoot() {
        Spring1D scroll = new Spring1D(0f, 460f, 43f);
        scroll.target = 1200f;
        float maxVal = 0f;
        boolean moving = true;
        int steps = 0;
        while (moving && steps < 400) {
            moving = scroll.step(0.008f, 0.8f, 3f);
            maxVal = Math.max(maxVal, scroll.value);
            steps++;
        }
        assertFalse("Scroll spring must settle", moving);
        assertEquals(1200f, scroll.value, 0.01f);
        assertTrue("Critically damped scroll spring must not visibly overshoot", maxVal <= 1205f);
    }

    @Test public void snapAndLargeDtAreBounded() {
        Spring1D spring = new Spring1D(10f, 500f, 22f);
        spring.target = 100f;
        spring.step(5.0f, 0.01f, 0.01f); // clamped to 0.05s internally -> stays finite
        assertTrue(Float.isFinite(spring.value));
        assertTrue(Float.isFinite(spring.velocity));
        spring.snap(42f);
        assertEquals(42f, spring.value, 0f);
        assertEquals(42f, spring.target, 0f);
        assertEquals(0f, spring.velocity, 0f);
    }
}
