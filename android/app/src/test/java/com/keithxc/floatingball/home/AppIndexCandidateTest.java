package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Random;
import org.junit.Test;

/** Differential checks isolate candidate pruning from exact matching and ranking. */
public class AppIndexCandidateTest {
    private void sameAsExhaustiveScan(AppIndex index, String raw) {
        String query = AppIndex.normalizeSearch(raw);
        String compact = query.replace(" ", "");
        List<AppIndex.AppItem> expected = index.getAllApps();
        if (!query.isEmpty()) {
            expected.removeIf(item -> AppIndex.scoreMatch(item, query, compact) == 0);
            expected.sort(Comparator.comparingInt((AppIndex.AppItem item) ->
                -AppIndex.scoreMatch(item, query, compact)).thenComparing(item -> item.sortKey));
        }
        assertEquals("Candidate filter must preserve all hits and stable ranks: " + raw,
            expected, index.filter(raw));
    }

    @Test public void everySearchFieldKeepsSubstringCandidatesIncludingCompactAndUnicodeQueries() {
        AppIndex index = AppIndexSearchStressTest.realIndex();
        List<AppIndex.AppItem> apps = new ArrayList<>();
        String[] labels = {"微信", "音乐", "地圖", "女声", "绿色工具", "🚀 Rocket", "École Tools",
            "Foo-Bar_Baz.Qux", "Alpha\u200bTools", "Work微信", "😀", "𠀀", "Same", "Same"};
        for (int i = 0; i < labels.length; i++) {
            apps.add(index.createItem(labels[i], "local.test" + i, null, null, (char) ('A' + i)));
        }
        apps.add(index.createItem("Other", "com.tencent.mm", null, null, 'Z'));
        apps.add(index.createItem("Another", "com.openai.chatgpt", null, null, (char) 0));
        index.replaceApps(apps, Collections.emptyList());
        for (AppIndex.AppItem app : apps) {
            for (String field : Arrays.asList(app.labelSearch, app.sortKey, app.initials,
                    app.pinyinInitials, app.phoneticInitials, app.aliases, app.packageLower,
                    app.compactPinyin, app.shuangpin, String.valueOf(app.shortcutLetter))) {
                // Every code-point-aligned substring tests absence of false negatives, not just prefixes.
                int[] points = field.codePoints().toArray();
                for (int start = 0; start < points.length; start++) {
                    for (int length = 1; length <= Math.min(5, points.length - start); length++) {
                        String query = new String(points, start, length);
                        sameAsExhaustiveScan(index, query);
                        StringBuilder spaced = new StringBuilder();
                        for (int j = start; j < start + length; j++) spaced.appendCodePoint(points[j]).append(' ');
                        sameAsExhaustiveScan(index, spaced.toString());
                    }
                }
            }
        }
    }

    @Test public void randomizedQueryOrderReloadAndSignatureCollisionsPreserveStableRanking() {
        AppIndex index = AppIndexSearchStressTest.realIndex();
        List<AppIndex.AppItem> apps = new ArrayList<>();
        String[] labels = {"照片工具", "Android Tool", "银行", "終端", "Same", "A wx note"};
        for (int i = 0; i < 240; i++) apps.add(index.createItem(labels[i % labels.length] + " " + (i % 10),
            "local.fixture" + i, null, null, (char) ('A' + i % 26)));
        Random random = new Random(0x4b444341L);
        List<String> queries = new ArrayList<>(Arrays.asList("", "wx", "wwxb", "ybhh", "yh", "tool",
            "vc pm gs jv", "zhaopiangongju", "zpgj", "同名", "not-found", "local", ".", "9", "a"));
        for (int round = 0; round < 3; round++) {
            Collections.shuffle(apps, random);
            index.replaceApps(apps, Collections.emptyList());
            Collections.shuffle(queries, random);
            for (String query : queries) sameAsExhaustiveScan(index, query);
        }
        index.replaceApps(Collections.emptyList(), Collections.emptyList());
        sameAsExhaustiveScan(index, "tool");
    }
}
