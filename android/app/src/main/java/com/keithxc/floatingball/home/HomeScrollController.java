package com.keithxc.floatingball.home;

import android.animation.ValueAnimator;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Coordinates spring-driven smooth scrolling, section anchors, and manual-scroll detection
 * for LauncherHomeActivity's full app list (aligned with FloatingBall's applauncher_motion).
 */
final class HomeScrollController {
    private static final int SCRUB_SCROLL_MARGIN_PX = 64;
    private static final int SCRUB_HEADER_SLACK_PX = 8;
    private static final int SCRUB_UPPER_THIRD_MAX_PX = 280;
    private static final int SECTION_SYNC_LEAD_PX = 48;

    interface Callbacks {
        boolean shouldIgnoreScrollEvent();
        void onManualScroll(int scrollY);
        default void onUserTouchScroll() {}
    }

    private static final class SectionAnchor {
        final char letter;
        final View header;
        final int firstItemIndex;
        final int itemCount;

        SectionAnchor(char letter, View header, int firstItemIndex, int itemCount) {
            this.letter = letter;
            this.header = header;
            this.firstItemIndex = firstItemIndex;
            this.itemCount = itemCount;
        }
    }

    private final ScrollView scrollView;
    private final LinearLayout contentContainer;
    private final Map<Character, SectionAnchor> sectionAnchors = new HashMap<>();
    private final List<SectionAnchor> sectionOrder = new ArrayList<>();

    // Critically damped spring for silky, velocity-continuous scrub scrolling without overshoot.
    private final Spring1D scrollSpring = new Spring1D(0f, 460f, 43f);
    private boolean scrollAnimating = false;
    private long lastFrameNanos = 0L;
    private boolean programmaticScroll = false;
    private final Runnable springTick = this::stepScrollSpring;

    HomeScrollController(ScrollView scrollView, LinearLayout contentContainer, Callbacks callbacks) {
        this.scrollView = scrollView;
        this.contentContainer = contentContainer;
        scrollView.setOnTouchListener((v, event) -> {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_MOVE) {
                stopAnimation();
                if (action == MotionEvent.ACTION_MOVE) callbacks.onUserTouchScroll();
            }
            return false;
        });
        scrollView.setOnScrollChangeListener((v, scrollX, scrollY, oldScrollX, oldScrollY) -> {
            if (programmaticScroll || callbacks.shouldIgnoreScrollEvent()) return;
            stopAnimation();
            callbacks.onManualScroll(scrollY);
        });
    }

    void clearSections() {
        sectionAnchors.clear();
        sectionOrder.clear();
    }

    void recordSection(char letter, View header, int firstItemIndex, int itemCount) {
        SectionAnchor anchor = new SectionAnchor(letter, header, firstItemIndex, itemCount);
        sectionAnchors.putIfAbsent(letter, anchor);
        sectionOrder.add(anchor);
    }

    int resolveItemIndex(char letter, int appIndex, int totalItems) {
        SectionAnchor anchor = sectionAnchors.get(letter);
        if (anchor == null || anchor.itemCount <= 0) return -1;
        int offset = Math.max(0, Math.min(anchor.itemCount - 1, appIndex));
        int idx = anchor.firstItemIndex + offset;
        return idx >= 0 && idx < totalItems ? idx : -1;
    }

    char sectionForScroll(int scrollY, boolean hasScrubSelection) {
        if (sectionOrder.isEmpty()) return 0;
        int n = sectionOrder.size();
        char[] letters = new char[n];
        int[] tops = new int[n];
        for (int i = 0; i < n; i++) {
            SectionAnchor s = sectionOrder.get(i);
            letters[i] = s.letter;
            tops[i] = viewTopInContent(s.header);
        }
        return HomeLogic.sectionForScroll(scrollY, letters, tops, SECTION_SYNC_LEAD_PX, hasScrubSelection);
    }

    int getScrollY() {
        return scrollView.getScrollY();
    }

    int currentTargetScrollY() {
        return scrollAnimating ? Math.round(scrollSpring.target) : scrollView.getScrollY();
    }

    void stopAnimation() {
        if (!scrollAnimating) return;
        scrollAnimating = false;
        scrollView.removeCallbacks(springTick);
        scrollSpring.snap(scrollView.getScrollY());
    }

    void stopFling() {
        stopAnimation();
        programmaticScroll = true;
        try {
            scrollView.fling(0);
        } finally {
            programmaticScroll = false;
        }
    }

    void scrollByManual(int dy) {
        stopAnimation();
        scrollView.scrollBy(0, dy);
    }

    void setScrollYProgrammatically(int y) {
        int maxScroll = Math.max(0, contentContainer.getHeight() - scrollView.getHeight());
        int clamped = Math.max(0, Math.min(maxScroll, y));
        programmaticScroll = true;
        try {
            scrollView.scrollTo(0, clamped);
        } finally {
            programmaticScroll = false;
        }
    }

    void scrollToValueSmooth(int desired, boolean animate) {
        int maxScroll = Math.max(0, contentContainer.getHeight() - scrollView.getHeight());
        int target = Math.max(0, Math.min(maxScroll, desired));
        int cur = scrollView.getScrollY();
        boolean shouldAnimate = animate && ValueAnimator.areAnimatorsEnabled();
        if (!shouldAnimate || (!scrollAnimating && Math.abs(target - cur) <= 2)) {
            stopAnimation();
            setScrollYProgrammatically(target);
            return;
        }
        if (!scrollAnimating) {
            scrollSpring.snap(cur);
            lastFrameNanos = SystemClock.elapsedRealtimeNanos();
            scrollAnimating = true;
            scrollView.postOnAnimation(springTick);
        }
        scrollSpring.target = target;
    }

    private void stepScrollSpring() {
        if (!scrollAnimating) return;
        long now = SystemClock.elapsedRealtimeNanos();
        float dt = Math.max(0.001f, Math.min(0.033f, (now - lastFrameNanos) / 1_000_000_000f));
        lastFrameNanos = now;
        boolean moving = scrollSpring.step(dt, 0.8f, 3f);
        setScrollYProgrammatically(Math.round(scrollSpring.value));
        if (moving) {
            scrollView.postOnAnimation(springTick);
        } else {
            scrollAnimating = false;
        }
    }

    void scrollToSectionAndApp(char letter, View targetView, boolean preferSectionTop, boolean animate) {
        int vpH = scrollView.getHeight();
        int contentH = contentContainer.getHeight();
        if (vpH <= 0 || contentH <= 0) return;

        SectionAnchor anchor = letter != 0 ? sectionAnchors.get(letter) : null;
        int headerTop = anchor != null && anchor.header != null ? viewTopInContent(anchor.header) : -1;
        int itemTop = -1;
        int itemBottom = -1;
        if (targetView != null) {
            itemTop = viewTopInContent(targetView);
            itemBottom = itemTop + targetView.getHeight();
        }
        if (headerTop < 0 && itemTop < 0) return;

        int maxScroll = Math.max(0, contentH - vpH);
        int desired = HomeLogic.sectionScrollTarget(
            currentTargetScrollY(), vpH, maxScroll, headerTop, itemTop, itemBottom,
            preferSectionTop, SCRUB_SCROLL_MARGIN_PX, SCRUB_HEADER_SLACK_PX, SCRUB_UPPER_THIRD_MAX_PX
        );
        scrollToValueSmooth(desired, animate);
    }

    int firstVisibleItemIndex(List<View> views) {
        int scrollY = scrollView.getScrollY();
        for (int i = 0; i < views.size(); i++) {
            View v = views.get(i);
            if (viewTopInContent(v) + v.getHeight() > scrollY + 16) return i;
        }
        return views.isEmpty() ? -1 : 0;
    }

    private int viewTopInContent(View target) {
        int top = target.getTop();
        View parent = target.getParent() instanceof View ? (View) target.getParent() : null;
        if (parent != null && parent != contentContainer) top += parent.getTop();
        return top;
    }
}
