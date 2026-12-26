package com.keithxc.floatingball.home;

/**
 * Frame-rate-independent underdamped harmonic spring ported from FloatingBall's Spring1D
 * for elastic wave scrubber motion and velocity-continuous list scrolling.
 */
public final class Spring1D {
    public float value;
    public float velocity;
    public float target;
    public float stiffness;
    public float damping;

    public Spring1D(float initial, float stiffness, float damping) {
        this.value = initial;
        this.target = initial;
        this.stiffness = stiffness;
        this.damping = damping;
    }

    public void snap(float v) {
        value = v;
        target = v;
        velocity = 0f;
    }

    public boolean step(float dtSec, float epsPos, float epsVel) {
        float rem = Math.max(0f, Math.min(0.05f, dtSec));
        while (rem > 1e-6f) {
            float h = Math.min(rem, 0.004f);
            float accel = stiffness * (target - value) - damping * velocity;
            velocity += accel * h;
            value += velocity * h;
            rem -= h;
        }
        if (Math.abs(target - value) <= epsPos && Math.abs(velocity) <= epsVel) {
            value = target;
            velocity = 0f;
            return false;
        }
        return true;
    }
}
