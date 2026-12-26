package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import com.ibm.icu.text.Transliterator;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.stream.Collectors;
import org.junit.Before;
import org.junit.Test;

public class AppIndexEnhancedSearchTest {
    private AppIndex index;

    @Before public void setUp() {
        Transliterator latin = Transliterator.getInstance(AppIndex.PINYIN_TRANSFORM);
        Transliterator syllables = Transliterator.getInstance(AppIndex.SYLLABLE_TRANSFORM);
        Transliterator simp = Transliterator.getInstance("Traditional-Simplified");
        index = new AppIndex(
            s -> latin.transliterate(s).toLowerCase(Locale.ROOT),
            syllables::transliterate,
            simp::transliterate
        );
    }

    private AppIndex.AppItem app(String label, String pkg) {
        return index.createItem(label, pkg, null, null, (char) 0);
    }

    private List<String> packages(String query) {
        return index.filter(query).stream().map(a -> a.packageName).collect(Collectors.toList());
    }

    @Test public void mehoCompactEnglishAndCamelCaseInitialsAreSearchable() {
        index.replaceApps(Arrays.asList(
            app("Meho", "com.keithxc.meho"),
            app("Google Photos", "com.google.android.apps.photos"),
            app("Clip Studio", "jp.co.celsys.clipstudiopaint"),
            app("GitHub", "com.github.android"),
            app("OneDrive", "com.microsoft.skydrive")
        ), Collections.emptyList());

        assertEquals(Arrays.asList("com.keithxc.meho"), packages("meho"));
        assertEquals(Arrays.asList("com.keithxc.meho"), packages("me'ho"));
        assertEquals(Arrays.asList("com.keithxc.meho"), packages("meh"));
        assertEquals(Arrays.asList("com.keithxc.meho"), packages("mihomo"));
        assertEquals(Arrays.asList("com.google.android.apps.photos"), packages("googlephotos"));
        assertEquals(Arrays.asList("jp.co.celsys.clipstudiopaint"), packages("clipstudio"));
        assertEquals(Arrays.asList("com.github.android"), packages("gh"));
        assertEquals(Arrays.asList("com.microsoft.skydrive"), packages("od"));
    }

    @Test public void traditionalAndSimplifiedChineseMatchBidirectionally() {
        index.replaceApps(Arrays.asList(
            app("相機", "com.sec.android.app.camera"),
            app("時鐘", "com.sec.android.app.clockpackage"),
            app("電話", "com.samsung.android.dialer"),
            app("計算機", "com.sec.android.app.popupcalculator"),
            app("备忘录", "local.notes")
        ), Collections.emptyList());

        assertEquals(Arrays.asList("com.sec.android.app.camera"), packages("相机"));
        assertEquals(Arrays.asList("com.sec.android.app.camera"), packages("相機"));
        assertEquals(Arrays.asList("com.sec.android.app.clockpackage"), packages("时钟"));
        assertEquals(Arrays.asList("com.samsung.android.dialer"), packages("电话"));
        assertEquals(Arrays.asList("com.sec.android.app.popupcalculator"), packages("计算机"));
        assertEquals(Arrays.asList("com.sec.android.app.popupcalculator"), packages("计算器"));
        assertEquals(Arrays.asList("local.notes"), packages("備忘錄"));
    }

    @Test public void launchFrequencyBoostsFrequentlyUsedAppsWithoutOverridingExactMatches() {
        index.replaceApps(Arrays.asList(
            app("Maps", "com.google.android.apps.maps"),
            app("Meho", "com.keithxc.meho"),
            app("Music", "local.music")
        ), Collections.emptyList());

        Map<String, Integer> counts = new HashMap<>();
        counts.put("com.keithxc.meho", 6);
        List<String> mHits = index.filter("m", counts).stream()
            .map(a -> a.packageName).collect(Collectors.toList());
        assertEquals("com.keithxc.meho", mHits.get(0));

        List<String> exactHits = index.filter("maps", counts).stream()
            .map(a -> a.packageName).collect(Collectors.toList());
        assertEquals(Arrays.asList("com.google.android.apps.maps"), exactHits);
    }

    @Test public void updatePinnedOrderUpdatesPinnedSectionDynamically() {
        index.replaceApps(Arrays.asList(
            app("Alpha", "pkg.a"),
            app("Meho", "com.keithxc.meho"),
            app("Zulu", "pkg.z")
        ), Arrays.asList("pkg.a"));
        assertEquals(1, index.getPinnedApps().size());
        assertEquals("pkg.a", index.getPinnedApps().get(0).packageName);

        index.updatePinnedOrder(Arrays.asList("com.keithxc.meho", "pkg.z"));
        assertEquals(2, index.getPinnedApps().size());
        assertEquals("com.keithxc.meho", index.getPinnedApps().get(0).packageName);
        assertEquals("pkg.z", index.getPinnedApps().get(1).packageName);
        assertEquals(AppIndex.SECTION_PINNED, index.getLetterBuckets().get(0).letter);
        assertEquals(2, index.getLetterBuckets().get(0).apps.size());
    }

    @Test public void launcherStoreSelectsOnlyRealUsedAppsCappedAtTwoRows() {
        List<String> installed = Arrays.asList(
            "com.tencent.mm", "com.android.chrome", "com.termux", "com.twitter.android",
            "com.reddit.frontpage", "com.android.settings", "com.openai.chatgpt",
            "com.google.android.apps.bard", "md.obsidian", "com.google.android.youtube",
            "com.keithxc.meho", "com.keithxc.silex"
        );
        Map<String, Integer> scores = new HashMap<>();
        scores.put("com.keithxc.meho", 54);
        scores.put("com.keithxc.silex", 30);
        scores.put("com.twitter.android", 15);
        scores.put("com.reddit.frontpage", 8);
        List<String> frequent = LauncherStore.selectFrequent(
            installed, scores, Arrays.asList("com.reddit.frontpage"), LauncherStore.MAX_FREQUENT
        );
        assertEquals(Arrays.asList("com.keithxc.meho", "com.keithxc.silex", "com.twitter.android"), frequent);
        assertFalse("Unused apps like WeChat must never be injected", frequent.contains("com.tencent.mm"));
        assertTrue(LauncherStore.selectFrequent(installed, Collections.emptyMap(), null, LauncherStore.MAX_FREQUENT).isEmpty());

        Map<String, Integer> many = new HashMap<>();
        for (int i = 0; i < installed.size(); i++) many.put(installed.get(i), i + 1);
        assertEquals(LauncherStore.MAX_FREQUENT,
            LauncherStore.selectFrequent(installed, many, null, LauncherStore.MAX_FREQUENT).size());

        long now = 10_000_000_000L;
        assertEquals(0, UsageStatsReader.computeScore(0, 0L, 0L, now));
        assertTrue(UsageStatsReader.computeScore(18, 82 * 60_000L, now - 60_000L, now)
            > UsageStatsReader.computeScore(2, 60_000L, now - 48 * 3600_000L, now));

        Map<String, Integer> decoded = LauncherStore.decodeCounts(LauncherStore.encodeCounts(scores));
        assertEquals(Integer.valueOf(54), decoded.get("com.keithxc.meho"));
        assertEquals(Integer.valueOf(30), decoded.get("com.keithxc.silex"));
        assertTrue(LauncherStore.decodeCounts("bad;=1;x=abc;y=0;z=-3").isEmpty());
    }

    @Test public void frequencyTintScalesMonotonicallyWithLogCurve() {
        assertEquals(0f, FrequencyTint.heat(0, 100), 0.0001f);
        float h1 = FrequencyTint.heat(1, 100);
        float h10 = FrequencyTint.heat(10, 100);
        float h100 = FrequencyTint.heat(100, 100);
        assertTrue(h1 > 0.1f && h1 < h10 && h10 < h100);
        assertEquals(1f, h100, 0.0001f);
        assertTrue("Single launch on fresh history should not saturate immediately",
            FrequencyTint.heat(1, 1) < 0.5f);
        assertEquals(FrequencyTint.FILL_COLD, FrequencyTint.fillColor(0f));
        assertEquals(FrequencyTint.FILL_HOT, FrequencyTint.fillColor(1f));
        assertEquals(FrequencyTint.BORDER_COLD, FrequencyTint.borderColor(0f));
        assertEquals(FrequencyTint.BORDER_HOT, FrequencyTint.borderColor(1f));
    }
}
