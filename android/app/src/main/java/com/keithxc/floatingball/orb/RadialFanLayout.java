package com.keithxc.floatingball.orb;

import com.keithxc.floatingball.core.FbSpecGen;
import java.util.ArrayList;
import java.util.List;

/**
 * Pure geometric engine for FloatingBall Android's fooView-dense multi-ring concentric fan:
 * - Ring 0 (inner): 6 compact system hubs in tight thumb reach (r = 58dp, d = 32dp)
 * - Ring 1 (middle): up to 9 live open / recently used apps (r = 96dp, d = 31dp)
 * - Ring 2 (outer, auto-expanded when >9 recent apps): up to 11 more recent apps (r = 132dp, d = 30dp)
 * Fully host-JVM unit-testable with zero Android framework dependencies.
 */
public final class RadialFanLayout {
    public static final int RING_INNER = 0;
    public static final int RING_OUTER = 1;
    public static final int RING_OUTER_2 = 2;
    public static final int RING1_CAPACITY = FbSpecGen.FAN_RING1_CAPACITY;
    public static final int RING2_CAPACITY = FbSpecGen.FAN_RING2_CAPACITY;
    public static final int MAX_OUTER_APPS = RING1_CAPACITY + RING2_CAPACITY;
    public static final int HIT_CENTER_CANCEL = -1;
    public static final int HIT_OUTSIDE = -2;

    public static final class SlotSpec {
        public final int ring;
        public final String id;
        public final String label;
        public final int accentColor;
        public final String packageName; // non-null for app slots

        public SlotSpec(int ring, String id, String label, int accentColor, String packageName) {
            this.ring = ring;
            this.id = id;
            this.label = label;
            this.accentColor = accentColor;
            this.packageName = packageName;
        }
    }

    public static final class PlacedSlot {
        public final SlotSpec spec;
        public final float cx;
        public final float cy;
        public final float radius;
        public final double angleRad;

        public PlacedSlot(SlotSpec spec, float cx, float cy, float radius, double angleRad) {
            this.spec = spec;
            this.cx = cx;
            this.cy = cy;
            this.radius = radius;
            this.angleRad = angleRad;
        }
    }

    public static final class LayoutResult {
        public final float originX;
        public final float originY;
        public final float innerRadius;
        public final float outerRadius;
        public final float outer2Radius;
        public final float deadzoneRadius;
        public final float maxReachRadius;
        public final List<PlacedSlot> slots;
        public final boolean hasOuterRing;
        public final boolean hasOuter2Ring;

        public LayoutResult(
            float originX, float originY,
            float innerRadius, float outerRadius, float outer2Radius,
            float deadzoneRadius, float maxReachRadius,
            List<PlacedSlot> slots, boolean hasOuterRing, boolean hasOuter2Ring
        ) {
            this.originX = originX;
            this.originY = originY;
            this.innerRadius = innerRadius;
            this.outerRadius = outerRadius;
            this.outer2Radius = outer2Radius;
            this.deadzoneRadius = deadzoneRadius;
            this.maxReachRadius = maxReachRadius;
            this.slots = slots;
            this.hasOuterRing = hasOuterRing;
            this.hasOuter2Ring = hasOuter2Ring;
        }
    }

    private RadialFanLayout() {}

    public static List<SlotSpec> defaultInnerSpecs() {
        List<SlotSpec> list = new ArrayList<>(6);
        list.add(new SlotSpec(RING_INNER, OrbIconPainter.ICON_LAUNCHER, "启动器", 0xFF7CC8FF, null));
        list.add(new SlotSpec(RING_INNER, OrbIconPainter.ICON_CONTROL, "控制面板", 0xFF9AA8FF, null));
        list.add(new SlotSpec(RING_INNER, OrbIconPainter.ICON_SCREENSHOT, "截屏", 0xFF38BDF8, null));
        list.add(new SlotSpec(RING_INNER, OrbIconPainter.ICON_LAST_APP, "上一应用", 0xFF86E0B8, null));
        list.add(new SlotSpec(RING_INNER, OrbIconPainter.ICON_NOTIFICATIONS, "通知栏", 0xFFFDE047, null));
        list.add(new SlotSpec(RING_INNER, OrbIconPainter.ICON_BACK, "返回", 0xFFF1F5F9, null));
        return list;
    }

    public static LayoutResult compute(
        float anchorX, float anchorY,
        float screenW, float screenH,
        float safeTop, float safeBottom,
        float density,
        boolean leftEdge,
        List<SlotSpec> innerSpecs,
        List<SlotSpec> outerSpecs
    ) {
        float dp = Math.max(1f, density);
        float innerSlotR = FbSpecGen.FAN_INNER_SLOT_RADIUS_DP * dp;
        float outer1SlotR = FbSpecGen.FAN_OUTER1_SLOT_RADIUS_DP * dp;
        float outer2SlotR = FbSpecGen.FAN_OUTER2_SLOT_RADIUS_DP * dp;
        float innerR = FbSpecGen.FAN_INNER_RADIUS_DP * dp;
        float outer1R = FbSpecGen.FAN_OUTER1_RADIUS_DP * dp;
        float outer2R = FbSpecGen.FAN_OUTER2_RADIUS_DP * dp;

        int totalOuter = outerSpecs == null ? 0 : Math.min(MAX_OUTER_APPS, outerSpecs.size());
        boolean hasOuter1 = totalOuter > 0;
        boolean hasOuter2 = totalOuter > RING1_CAPACITY;

        float outermostExtent = hasOuter2 ? (outer2R + outer2SlotR)
            : (hasOuter1 ? (outer1R + outer1SlotR) : (innerR + innerSlotR));

        float margin = 6f * dp;
        float minY = safeTop + margin + outermostExtent * 0.78f;
        float maxY = screenH - safeBottom - margin - outermostExtent * 0.78f;
        float originY = anchorY;
        if (maxY > minY) {
            originY = Math.max(minY, Math.min(maxY, anchorY));
        }

        double centerDeg = leftEdge ? 0.0 : 180.0;
        double innerSweepDeg = FbSpecGen.FAN_INNER_SWEEP_DEG;
        if (anchorY < safeTop + 110f * dp) {
            centerDeg = leftEdge ? 26.0 : 154.0;
            innerSweepDeg = 132.0;
        } else if (anchorY > screenH - safeBottom - 110f * dp) {
            centerDeg = leftEdge ? -26.0 : 206.0;
            innerSweepDeg = 132.0;
        }

        List<PlacedSlot> rawSlots = new ArrayList<>();
        placeRing(rawSlots, innerSpecs, RING_INNER, anchorX, originY, innerR, innerSlotR, centerDeg, innerSweepDeg, leftEdge);

        if (hasOuter1) {
            int n1 = Math.min(RING1_CAPACITY, totalOuter);
            List<SlotSpec> ring1 = outerSpecs.subList(0, n1);
            double sweep1 = n1 <= 1 ? 0.0 : Math.min(168.0, (n1 - 1) * 21.0);
            placeRing(rawSlots, ring1, RING_OUTER, anchorX, originY, outer1R, outer1SlotR, centerDeg, sweep1, leftEdge);
        }
        if (hasOuter2) {
            int n2 = totalOuter - RING1_CAPACITY;
            List<SlotSpec> ring2 = outerSpecs.subList(RING1_CAPACITY, totalOuter);
            double sweep2 = n2 <= 1 ? 0.0 : Math.min(168.0, (n2 - 1) * 16.5);
            placeRing(rawSlots, ring2, RING_OUTER_2, anchorX, originY, outer2R, outer2SlotR, centerDeg, sweep2, leftEdge);
        }

        float minSlotX = Float.MAX_VALUE;
        float maxSlotX = -Float.MAX_VALUE;
        float minSlotY = Float.MAX_VALUE;
        float maxSlotY = -Float.MAX_VALUE;
        for (PlacedSlot s : rawSlots) {
            minSlotX = Math.min(minSlotX, s.cx - s.radius);
            maxSlotX = Math.max(maxSlotX, s.cx + s.radius);
            minSlotY = Math.min(minSlotY, s.cy - s.radius);
            maxSlotY = Math.max(maxSlotY, s.cy + s.radius);
        }

        float shiftX = 0f;
        float shiftY = 0f;
        if (!rawSlots.isEmpty()) {
            if (minSlotX < margin) shiftX = margin - minSlotX;
            else if (maxSlotX > screenW - margin) shiftX = (screenW - margin) - maxSlotX;
            if (minSlotY < safeTop + margin) shiftY = (safeTop + margin) - minSlotY;
            else if (maxSlotY > screenH - safeBottom - margin) shiftY = (screenH - safeBottom - margin) - maxSlotY;
        }

        List<PlacedSlot> clamped = new ArrayList<>(rawSlots.size());
        for (PlacedSlot s : rawSlots) {
            float fx = s.cx + shiftX;
            float fy = s.cy + shiftY;
            double ang = Math.atan2(fy - anchorY, fx - anchorX);
            clamped.add(new PlacedSlot(s.spec, fx, fy, s.radius, ang));
        }

        float deadzoneR = FbSpecGen.FAN_DEADZONE_DP * dp;
        float maxReachR = outermostExtent + 46f * dp;
        return new LayoutResult(
            anchorX, anchorY, innerR, outer1R, outer2R,
            deadzoneR, maxReachR, clamped, hasOuter1, hasOuter2
        );
    }

    private static void placeRing(
        List<PlacedSlot> out,
        List<SlotSpec> specs,
        int assignedRing,
        float ox, float oy,
        float ringR, float slotR,
        double centerDeg, double sweepDeg,
        boolean leftEdge
    ) {
        if (specs == null || specs.isEmpty()) return;
        int n = specs.size();
        double startDeg = leftEdge ? (centerDeg - sweepDeg * 0.5) : (centerDeg + sweepDeg * 0.5);
        double stepDeg = n > 1 ? (sweepDeg / (n - 1)) * (leftEdge ? 1.0 : -1.0) : 0.0;
        for (int i = 0; i < n; i++) {
            double deg = n == 1 ? centerDeg : (startDeg + stepDeg * i);
            double rad = Math.toRadians(deg);
            float cx = ox + (float) (Math.cos(rad) * ringR);
            float cy = oy + (float) (Math.sin(rad) * ringR);
            SlotSpec src = specs.get(i);
            SlotSpec spec = src.ring == assignedRing
                ? src
                : new SlotSpec(assignedRing, src.id, src.label, src.accentColor, src.packageName);
            out.add(new PlacedSlot(spec, cx, cy, slotR, rad));
        }
    }

    /**
     * Dense multi-ring hit testing:
     * - Returns HIT_CENTER_CANCEL (-1) inside anchor deadzone.
     * - Returns HIT_OUTSIDE (-2) beyond maxReachRadius (or outside slot halos in tap mode).
     * - Returns slot index [0..slots.size()-1] when targeting a slot.
     */
    public static int hitTest(LayoutResult layout, float x, float y, boolean magnetizedFlick) {
        if (layout == null || layout.slots.isEmpty()) return HIT_OUTSIDE;
        float dx = x - layout.originX;
        float dy = y - layout.originY;
        float dist = (float) Math.hypot(dx, dy);
        if (dist <= layout.deadzoneRadius) return HIT_CENTER_CANCEL;

        // 1. Direct touch hit inside any slot circle (tight 1.18x halo avoids dense-ring steals).
        int bestDirect = -1;
        float bestDirectDist = Float.MAX_VALUE;
        for (int i = 0; i < layout.slots.size(); i++) {
            PlacedSlot s = layout.slots.get(i);
            float d = (float) Math.hypot(x - s.cx, y - s.cy);
            if (d <= s.radius * FbSpecGen.HIT_HALO_MULTIPLIER && d < bestDirectDist) {
                bestDirectDist = d;
                bestDirect = i;
            }
        }
        if (bestDirect >= 0) return bestDirect;

        if (!magnetizedFlick || dist > layout.maxReachRadius) return HIT_OUTSIDE;

        // 2. Magnetized flick mode: partition cleanly into Ring 0 / Ring 1 / Ring 2 by radius.
        int targetRing;
        if (!layout.hasOuterRing || dist < (layout.innerRadius + layout.outerRadius) * 0.5f) {
            targetRing = RING_INNER;
        } else if (!layout.hasOuter2Ring || dist < (layout.outerRadius + layout.outer2Radius) * 0.5f) {
            targetRing = RING_OUTER;
        } else {
            targetRing = RING_OUTER_2;
        }

        double fingerAng = Math.atan2(dy, dx);
        int bestIdx = -1;
        double bestAngDiff = Math.toRadians(FbSpecGen.FAN_FLICK_ANGLE_TOLERANCE_DEG);
        for (int i = 0; i < layout.slots.size(); i++) {
            PlacedSlot s = layout.slots.get(i);
            if (s.spec.ring != targetRing) continue;
            double diff = Math.abs(normalizeAngle(fingerAng - s.angleRad));
            if (diff < bestAngDiff) {
                bestAngDiff = diff;
                bestIdx = i;
            }
        }
        return bestIdx >= 0 ? bestIdx : HIT_OUTSIDE;
    }

    private static double normalizeAngle(double rad) {
        double a = rad;
        while (a > Math.PI) a -= Math.PI * 2.0;
        while (a < -Math.PI) a += Math.PI * 2.0;
        return a;
    }
}
