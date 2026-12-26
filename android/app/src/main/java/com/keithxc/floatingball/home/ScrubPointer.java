package com.keithxc.floatingball.home;

/** A scrub may only finish with the finger that began it. */
final class ScrubPointer {
    private int active = -1;
    void begin(int id) { active = id; }
    int id() { return active; }
    boolean ends(int id) { return active >= 0 && active == id; }
    void reset() { active = -1; }
}
