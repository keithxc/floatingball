package com.keithxc.floatingball.home;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.DisplayCutout;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Toast;
import com.keithxc.floatingball.core.LauncherConfig;
import com.keithxc.floatingball.home.AppIndex.AppItem;
import com.keithxc.floatingball.orb.OrbOverlayService;
import com.keithxc.floatingball.orb.RecentAppsTracker;
import com.keithxc.floatingball.ui.SettingsActivity;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * FloatingBall Android standalone OLED launcher:
 * - Dual-edge (left + right) Spring1D A-Z wave rails aligned with desktop FloatingBall
 * - Live direct-commit search (English, Pinyin, Xiaohe Shuangpin, camelCase, Simplified/Traditional)
 * - Real-time installed-app auto-sync and isolated bitmap icons
 * - Real UsageStats-driven frequent apps (capped at 2 rows) and log-normalized row heatmap depth
 * - Compact top weather chip and live device telemetry bar
 */
public final class LauncherHomeActivity extends Activity
    implements AlphabetWaveBar.Listener, HomeViews.AppClickHandler {
    private static final int MANUAL_SCROLL_CLEAR_PX = 36;

    private final AppIndex appIndex = new AppIndex();
    private final ExecutorService loader = Executors.newSingleThreadExecutor();
    private final Handler handler = new Handler(Looper.getMainLooper());

    private LinearLayout rootContainer;
    private HomeViews.HeaderViews headerViews;
    private HomeViews.SearchBarViews searchBarViews;
    private ScrollView appScroll;
    private LinearLayout contentContainer;
    private AlphabetWaveBar waveBar;
    private CatalogWatcher catalogWatcher;
    private HomeSearchController searchController;

    private String query = "";
    private int selectedIndex = -1;
    private List<AppItem> currentItems = new ArrayList<>();
    private final List<View> selectableViews = new ArrayList<>();
    private final Set<String> frequentPackages = new HashSet<>();
    private Map<String, Integer> launchCounts = new HashMap<>();
    private int allAppCount = 0;
    private boolean indexLoaded = false;
    private boolean rebuildingContent = false;
    private volatile String lastCatalogFingerprint = "";
    private volatile WeatherClient.Snapshot weatherSnapshot;

    private final HomeSession session = new HomeSession();
    private final HomeScrubState scrubState = new HomeScrubState();
    private HomeScrollController scrollController;

    private final Runnable clockTicker = new Runnable() {
        @Override public void run() {
            HomeViews.updateHeaderStatus(LauncherHomeActivity.this, headerViews, weatherSnapshot);
            handler.postDelayed(this, 15000L);
        }
    };

    @Override protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().setDecorFitsSystemWindows(false);
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setAttributes(lp);
        getWindow().setStatusBarColor(HomeViews.BG_OLED);
        getWindow().setNavigationBarColor(HomeViews.BG_OLED);
        weatherSnapshot = WeatherClient.cached(this);
        setContentView(buildLayout());
        applySystemBarsVisibility();
        catalogWatcher = new CatalogWatcher(this, handler, () -> reloadAppsAsync(true));
        catalogWatcher.register();
        reloadAppsAsync(false);
        refreshWeatherAsync(false);
    }

    @Override protected void onResume() {
        super.onResume();
        applySystemBarsVisibility();
        if (rootContainer != null) rootContainer.requestApplyInsets();
        OrbOverlayService.startSafe(this);
        RecentAppsTracker.get().onWindowPackageChanged(this, getPackageName());
        HomeViews.updateHeaderStatus(this, headerViews, weatherSnapshot);
        handler.removeCallbacks(clockTicker);
        handler.post(clockTicker);
        checkCatalogAndUsageAsync();
        refreshWeatherAsync(false);
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applySystemBarsVisibility();
    }

    private void applySystemBarsVisibility() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller == null) return;
        controller.setSystemBarsBehavior(
            WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        if (LauncherConfig.isHideLauncherStatusBar(this)) {
            controller.hide(WindowInsets.Type.statusBars());
        } else {
            controller.show(WindowInsets.Type.statusBars());
        }
    }

    @Override protected void onPause() {
        if (waveBar != null) waveBar.cancelActiveScrub();
        if (scrollController != null) scrollController.stopAnimation();
        handler.removeCallbacks(clockTicker);
        super.onPause();
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (searchController != null) searchController.hideIme();
        resetToTopHome(true);
    }

    @Override protected void onDestroy() {
        if (catalogWatcher != null) catalogWatcher.unregister();
        if (scrollController != null) scrollController.stopAnimation();
        session.destroy();
        handler.removeCallbacksAndMessages(null);
        loader.shutdownNow();
        super.onDestroy();
    }

    @Override public void onBackPressed() {
        if (!query.isEmpty()) clearSearch();
        else if (searchController != null && searchController.isFocused()) searchController.hideIme();
        else if (scrubState.isScrubSelected()) {
            clearScrubSelection(false);
            syncWaveRailLetterToScroll(scrollController.getScrollY());
        } else if (scrollController.getScrollY() > 0) {
            scrollController.scrollToValueSmooth(0, true);
        }
    }

    private View buildLayout() {
        float density = Math.max(1f, getResources().getDisplayMetrics().density);
        int padH = Math.round(6f * density);
        int railInset = Math.round(24f * density);

        rootContainer = new LinearLayout(this);
        rootContainer.setOrientation(LinearLayout.VERTICAL);
        rootContainer.setBackgroundColor(HomeViews.BG_OLED);
        rootContainer.setFocusableInTouchMode(true);
        rootContainer.setPadding(padH, Math.round(12f * density), padH, Math.round(12f * density));
        rootContainer.setOnApplyWindowInsetsListener((v, insets) -> {
            boolean hideStatusBar = LauncherConfig.isHideLauncherStatusBar(this);
            int statusTop = insets.getInsetsIgnoringVisibility(WindowInsets.Type.statusBars()).top;
            int cutoutTop = insets.getInsets(WindowInsets.Type.displayCutout()).top;
            DisplayCutout cutout = insets.getDisplayCutout();
            int screenW = v.getWidth() > 0 ? v.getWidth() : getResources().getDisplayMetrics().widthPixels;
            boolean flankCenterCutout = false;
            if (hideStatusBar && cutout != null && cutoutTop > 0) {
                Rect topRect = cutout.getBoundingRectTop();
                if (topRect != null && !topRect.isEmpty()) {
                    flankCenterCutout = HomeLogic.canFlankTopCutout(
                        topRect.left, topRect.right, topRect.bottom, screenW);
                }
            }
            int top;
            if (hideStatusBar && flankCenterCutout) {
                top = Math.round(3f * density);
                HomeViews.applyTopCutoutFlank(this, headerViews, Math.max(0, cutoutTop - top), true);
            } else if (hideStatusBar) {
                top = Math.max(cutoutTop + Math.round(2f * density), Math.round(10f * density));
                HomeViews.applyTopCutoutFlank(this, headerViews, 0, false);
            } else {
                top = Math.max(statusTop + Math.round(4f * density), Math.round(28f * density));
                HomeViews.applyTopCutoutFlank(this, headerViews, 0, false);
            }
            int navBottom = insets.getInsetsIgnoringVisibility(WindowInsets.Type.navigationBars()).bottom;
            int imeBottom = insets.getInsets(WindowInsets.Type.ime()).bottom;
            int bottom = Math.max(navBottom, imeBottom) + Math.round(4f * density);
            v.setPadding(padH, top, padH, bottom);
            return insets;
        });

        headerViews = HomeViews.buildHeader(
            this,
            v -> HomeAppActions.showWeatherCityDialog(this, () -> refreshWeatherAsync(true)),
            v -> {
                reloadAppsAsync(true);
                refreshWeatherAsync(true);
                Toast.makeText(this, "正在刷新应用与天气…", Toast.LENGTH_SHORT).show();
            },
            v -> startActivity(new Intent(this, SettingsActivity.class))
        );
        HomeViews.updateHeaderStatus(this, headerViews, weatherSnapshot);
        rootContainer.addView(headerViews.root);

        searchBarViews = HomeViews.buildSearchBar(this, v -> {
            if (!query.isEmpty()) clearSearch();
            else if (searchController != null) searchController.focusAndShowIme();
        });
        searchController = new HomeSearchController(this, searchBarViews.editText, rootContainer,
            new HomeSearchController.Callbacks() {
                @Override public void onFocusChanged(boolean focused) {
                    updateSearchBarUi(query.isEmpty() ? allAppCount : currentItems.size());
                }
                @Override public void onQueryEdited(String next) { applyQueryChange(next); }
                @Override public void onSubmit() { submitSearch(); }
            });
        rootContainer.addView(searchBarViews.root);
        rootContainer.addView(searchBarViews.statusHintView);

        FrameLayout listHost = new FrameLayout(this);
        appScroll = new ScrollView(this);
        appScroll.setVerticalScrollBarEnabled(false);
        contentContainer = new LinearLayout(this);
        contentContainer.setOrientation(LinearLayout.VERTICAL);
        contentContainer.setPadding(railInset, 0, railInset, Math.round(12f * density));
        appScroll.addView(contentContainer, new ViewGroup.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
        ));
        scrollController = new HomeScrollController(appScroll, contentContainer, new HomeScrollController.Callbacks() {
            @Override public boolean shouldIgnoreScrollEvent() { return rebuildingContent || scrubState.isScrubbing(); }
            @Override public void onManualScroll(int scrollY) { handleManualScroll(scrollY); }
            @Override public void onUserTouchScroll() {
                if (searchController != null && searchController.isFocused()) searchController.hideIme();
            }
        });
        listHost.addView(appScroll, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT
        ));

        waveBar = new AlphabetWaveBar(this, this, item -> appIndex.ensureIcon(this, item));
        listHost.addView(waveBar, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT
        ));

        rootContainer.addView(listHost, new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f
        ));
        updateSearchBarUi(0);
        return rootContainer;
    }

    private void applyQueryChange(String nextQuery) {
        if (nextQuery.equals(query)) return;
        if (waveBar != null) waveBar.cancelActiveScrub();
        scrollController.stopAnimation();
        scrubState.clear();
        query = nextQuery;
        selectedIndex = query.isEmpty() ? -1 : 0;
        renderContent();
        scrollController.setScrollYProgrammatically(0);
    }

    private void clearSearch() {
        if (searchController != null) searchController.hideIme();
        if (query.isEmpty() && !scrubState.isScrubSelected() && scrollController.getScrollY() == 0) return;
        resetToTopHome(true);
    }

    private void submitSearch() {
        if (!indexLoaded) return;
        if (!currentItems.isEmpty()) {
            int idx = selectedIndex >= 0 && selectedIndex < currentItems.size() ? selectedIndex : 0;
            launchApp(currentItems.get(idx));
        } else if (session.canSearch(query)) {
            launchWebSearch(query);
        }
    }

    private void checkCatalogAndUsageAsync() {
        if (!indexLoaded) return;
        loader.execute(() -> {
            Context appCtx = getApplicationContext();
            if (!AppCatalogLoader.catalogFingerprint(appCtx).equals(lastCatalogFingerprint)) {
                runOnUiThread(() -> reloadAppsAsync(true));
                return;
            }
            Map<String, Integer> next = LauncherStore.getEffectiveUsageScores(appCtx);
            if (!next.equals(launchCounts)) runOnUiThread(() -> { launchCounts = next; refreshFrequentSection(true); });
        });
    }

    private void refreshWeatherAsync(boolean force) {
        WeatherClient.refreshAsync(this, weatherSnapshot, force, snap -> {
            weatherSnapshot = snap;
            runOnUiThread(() -> {
                if (!isDestroyed() && headerViews != null) {
                    HomeViews.updateHeaderStatus(this, headerViews, weatherSnapshot);
                }
            });
        });
    }

    private void reloadAppsAsync(boolean preserveQuery) {
        long token = session.beginLoad();
        if (!preserveQuery) {
            indexLoaded = false;
            currentItems = new ArrayList<>();
        }
        loader.execute(() -> {
            if (!session.accepts(token)) return;
            Context appCtx = getApplicationContext();
            String fp = AppCatalogLoader.catalogFingerprint(appCtx);
            List<String> installed = new ArrayList<>();
            appIndex.loadFast(appCtx, new ArrayList<>());
            for (AppItem item : appIndex.getAllApps()) installed.add(item.packageName);
            Map<String, Integer> scores = LauncherStore.getEffectiveUsageScores(appCtx);
            List<String> frequent = LauncherStore.getFrequentPackages(appCtx, installed, scores);
            appIndex.updatePinnedOrder(frequent);
            lastCatalogFingerprint = fp;

            runOnUiThread(() -> {
                if (!session.accepts(token)) return;
                indexLoaded = true;
                launchCounts = scores;
                frequentPackages.clear();
                frequentPackages.addAll(frequent);
                scrubState.clear();
                scrollController.stopAnimation();
                selectedIndex = query.isEmpty() ? -1 : 0;
                if (waveBar != null) {
                    waveBar.setBuckets(appIndex.getLetterBuckets());
                    waveBar.setHighlightedLetter((char) 0);
                }
                int savedScroll = preserveQuery ? scrollController.getScrollY() : 0;
                renderContent();
                scrollController.setScrollYProgrammatically(query.isEmpty() ? savedScroll : 0);
            });
            if (!session.accepts(token) || Thread.currentThread().isInterrupted()) return;
            appIndex.hydrateRemainingIcons(appCtx);
            runOnUiThread(() -> {
                if (session.accepts(token)) {
                    HomeViews.refreshIconsInPlace(this, currentItems, selectableViews);
                    if (waveBar != null) waveBar.invalidate();
                }
            });
        });
    }

    private void renderContent() {
        float density = Math.max(1f, getResources().getDisplayMetrics().density);
        int railInset = Math.round(24f * density);
        int bottomPad = Math.round(12f * density);
        rebuildingContent = true;
        try {
            contentContainer.removeAllViews();
            selectableViews.clear();
            scrollController.clearSections();
            session.rendered(query, false, false);
            if (!indexLoaded) {
                if (waveBar != null) waveBar.setVisibility(View.GONE);
                updateSearchBarUi(0);
                return;
            }
            boolean idle = query.isEmpty();
            contentContainer.setPadding(idle ? railInset : 0, 0, idle ? railInset : 0, bottomPad);
            if (idle) {
                if (waveBar != null) waveBar.setVisibility(View.VISIBLE);
                renderIdleHome();
            } else {
                if (waveBar != null) {
                    waveBar.setHighlightedLetter((char) 0);
                    waveBar.setVisibility(View.GONE);
                }
                renderSearchResults();
            }
        } finally {
            rebuildingContent = false;
        }
    }

    private void renderIdleHome() {
        List<AppItem> frequent = appIndex.getPinnedApps();
        if (frequent.size() > LauncherStore.MAX_FREQUENT) frequent = frequent.subList(0, LauncherStore.MAX_FREQUENT);
        List<AppItem> all = appIndex.getAllApps();
        allAppCount = all.size();
        currentItems = new ArrayList<>(frequent.size() + allAppCount);
        currentItems.addAll(frequent);
        currentItems.addAll(all);
        clampSelection();
        updateSearchBarUi(allAppCount);
        if (!frequent.isEmpty()) {
            View freqHdr = HomeViews.makeSectionLabel(this, "★ 常用", true);
            contentContainer.addView(freqHdr);
            scrollController.recordSection(AppIndex.SECTION_PINNED, freqHdr, 0, frequent.size());
            HomeViews.populateIconGrid(this, contentContainer, appIndex, frequent, launchCounts, 0, selectedIndex, selectableViews, this);
        }
        if (!all.isEmpty()) {
            contentContainer.addView(HomeViews.makeSectionLabel(this, "全部应用 (" + all.size() + ")", false));
            HomeViews.populateSectionedCompactList(this, contentContainer, appIndex, all, launchCounts,
                frequent.size(), selectedIndex, selectableViews, scrollController::recordSection, this);
        }
    }

    private void renderSearchResults() {
        List<AppItem> matches = appIndex.filter(query, launchCounts);
        currentItems = matches;
        clampSelection();
        updateSearchBarUi(matches.size());
        session.rendered(query, indexLoaded, matches.isEmpty());
        if (matches.isEmpty()) {
            String renderedQuery = query;
            contentContainer.addView(HomeViews.makeWebSearchRow(this, query, v -> {
                if (session.canSearch(renderedQuery)) launchWebSearch(renderedQuery);
            }));
            return;
        }
        HomeViews.populateCompactList(this, contentContainer, appIndex, matches, launchCounts, 0, selectedIndex, true, selectableViews, this);
    }

    private void updateSearchBarUi(int count) {
        boolean focused = searchController != null && searchController.isFocused();
        HomeViews.applySearchBarUi(this, searchBarViews, query, focused, scrubState, count);
    }

    @Override public void onAppClick(AppItem item) { launchApp(item); }

    @Override public void onAppLongClick(View anchor, AppItem item) {
        if (searchController != null) searchController.hideIme();
        HomeAppActions.showMenu(this, anchor, item, frequentPackages.contains(item.packageName),
            () -> removeFromFrequent(item));
    }

    private void removeFromFrequent(AppItem item) {
        LauncherStore.removeFromFrequent(this, item.packageName);
        launchCounts.remove(item.packageName);
        refreshFrequentSection(true);
        Toast.makeText(this, "已移出常用：" + item.label, Toast.LENGTH_SHORT).show();
    }

    private void refreshFrequentSection(boolean preserveScroll) {
        List<String> installed = new ArrayList<>();
        for (AppItem a : appIndex.getAllApps()) installed.add(a.packageName);
        List<String> updated = LauncherStore.getFrequentPackages(this, installed, launchCounts);
        frequentPackages.clear();
        frequentPackages.addAll(updated);
        appIndex.updatePinnedOrder(updated);
        if (waveBar != null) waveBar.setBuckets(appIndex.getLetterBuckets());
        int savedScroll = preserveScroll ? scrollController.getScrollY() : 0;
        renderContent();
        scrollController.setScrollYProgrammatically(savedScroll);
    }

    private void launchApp(AppItem item) {
        if (searchController != null) searchController.hideIme();
        LauncherStore.bumpLaunchCount(this, item.packageName);
        launchCounts.put(item.packageName, launchCounts.getOrDefault(item.packageName, 0) + 4);
        if (HomeAppActions.launch(this, catalogWatcher != null ? catalogWatcher.launcherApps() : null, item)) {
            RecentAppsTracker.get().onWindowPackageChanged(this, item.packageName);
            resetToTopHome(false);
            refreshFrequentSection(false);
        }
    }

    private void launchWebSearch(String q) {
        if (searchController != null) searchController.hideIme();
        if (HomeAppActions.webSearch(this, q)) resetToTopHome(false);
    }

    private void resetToTopHome(boolean animateScroll) {
        if (waveBar != null) waveBar.cancelActiveScrub();
        scrollController.stopAnimation();
        boolean hadQuery = !query.isEmpty();
        query = "";
        if (searchController != null) searchController.setTextProgrammatically("");
        scrubState.clear();
        if (waveBar != null) waveBar.setHighlightedLetter((char) 0);
        if (hadQuery) {
            selectedIndex = -1;
            renderContent();
            scrollController.setScrollYProgrammatically(0);
        } else {
            setSelectedIndex(-1);
            updateSearchBarUi(allAppCount);
            if (animateScroll) scrollController.scrollToValueSmooth(0, true);
            else scrollController.setScrollYProgrammatically(0);
        }
    }

    private void clampSelection() {
        if (currentItems.isEmpty()) selectedIndex = -1;
        else if (selectedIndex >= currentItems.size()) selectedIndex = currentItems.size() - 1;
    }

    @Override public void onScrubUpdate(char letter, List<AppItem> bucketApps, int appIndex, boolean lockedLetter, boolean cancelled) {
        if (!indexLoaded || !query.isEmpty()) return;
        if (searchController != null && searchController.isFocused()) searchController.hideIme();
        int resolvedIdx = cancelled ? -1 : scrollController.resolveItemIndex(letter, appIndex, currentItems.size());
        HomeScrubState.UpdateResult res = scrubState.onUpdate(
            letter, bucketApps != null ? bucketApps.size() : 0, appIndex, lockedLetter, cancelled,
            scrollController.getScrollY(), resolvedIdx, selectedIndex
        );
        if (res.startedScrub) scrollController.stopFling();
        if (res.cancelled) {
            setSelectedIndex(-1);
            if (waveBar != null) waveBar.setHighlightedLetter((char) 0);
            updateSearchBarUi(allAppCount);
            return;
        }
        if (res.selectionChanged) {
            setSelectedIndex(res.targetSelectedIndex);
            if (waveBar != null) waveBar.setHighlightedLetter(res.railHighlightLetter);
            scrollController.scrollToSectionAndApp(
                letter, viewAt(res.targetSelectedIndex), res.preferSectionTop, true
            );
        }
        updateSearchBarUi(allAppCount);
    }

    @Override public void onScrubBrowse(char letter, List<AppItem> bucketApps, int appIndex, boolean quickTap) {
        if (!indexLoaded || !query.isEmpty()) return;
        int resolvedIdx = scrollController.resolveItemIndex(letter, appIndex, currentItems.size());
        HomeScrubState.ReleaseResult res = scrubState.onRelease(
            letter, bucketApps != null ? bucketApps.size() : 0, appIndex, quickTap, resolvedIdx);
        setSelectedIndex(res.targetSelectedIndex);
        if (waveBar != null) waveBar.setHighlightedLetter(res.railHighlightLetter);
        scrollController.scrollToSectionAndApp(letter, viewAt(res.targetSelectedIndex), res.preferSectionTop, true);
        scrubState.recordLandedScrollY(scrollController.currentTargetScrollY());
        updateSearchBarUi(allAppCount);
    }

    @Override public void onScrubCancel() {
        HomeScrubState.CancelResult res = scrubState.onCancel();
        clearScrubSelection(true);
        if (res.restoreScroll) {
            scrollController.scrollToValueSmooth(res.restoreScrollY, true);
            syncWaveRailLetterToScroll(res.restoreScrollY);
        }
    }

    private void handleManualScroll(int scrollY) {
        if (scrubState.onManualScroll(scrollY, MANUAL_SCROLL_CLEAR_PX)) { setSelectedIndex(-1); updateSearchBarUi(allAppCount); }
        syncWaveRailLetterToScroll(scrollY);
    }

    private void clearScrubSelection(boolean clearRailHighlight) {
        scrubState.clearSelectionOnly();
        setSelectedIndex(-1);
        if (clearRailHighlight && waveBar != null) waveBar.setHighlightedLetter((char) 0);
        if (query.isEmpty()) updateSearchBarUi(allAppCount);
    }

    private void syncWaveRailLetterToScroll(int scrollY) {
        if (waveBar != null && waveBar.getVisibility() == View.VISIBLE) {
            waveBar.setHighlightedLetter(scrollController.sectionForScroll(scrollY, scrubState.isScrubSelected()));
        }
    }

    private View viewAt(int index) { return index >= 0 && index < selectableViews.size() ? selectableViews.get(index) : null; }

    private void setSelectedIndex(int next) {
        int previous = selectedIndex;
        selectedIndex = next;
        if (previous != next) { updateSelection(previous); updateSelection(next); }
        else if (next >= 0) updateSelection(next);
    }

    private void updateSelection(int index) {
        if (index >= 0 && index < selectableViews.size()) {
            HomeViews.setSelected(selectableViews.get(index), !scrubState.isCancelled() && index == selectedIndex);
        }
    }
}
