package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.stream.Collectors;
import org.junit.Before;
import org.junit.Test;

public class AppIndexSearchBoundsTest {
    private AppIndex index;
    @Before public void setUp() { index = AppIndexSearchStressTest.realIndex(); }
    private AppIndex.AppItem app(String label, String pkg) {
        return index.createItem(label, pkg, null, null, (char) 0);
    }
    private void load(AppIndex.AppItem... apps) {
        index.replaceApps(Arrays.asList(apps), Collections.emptyList());
    }
    private List<String> packages(String query) {
        return index.filter(query).stream().map(a -> a.packageName).collect(Collectors.toList());
    }

    @Test public void composedDecomposedToneWidthAndCaseQueriesAgree() {
        load(app("École", "school"), app("微信", "wechat"), app("E\u0301clair", "pastry"));
        assertEquals(Arrays.asList("school"), packages("E\u0301COLE"));
        assertEquals(Arrays.asList("school"), packages("ÉＣＯＬＥ"));
        assertEquals(Arrays.asList("pastry"), packages("éclair"));
        assertEquals(Arrays.asList("wechat"), packages("wēi xìn"));
        assertEquals(Arrays.asList("wechat"), packages("ｗｗｘｂ"));
        assertEquals(Arrays.asList("wechat"), packages("ＷＥＩＸＩＮ"));
    }

    @Test public void unicodeWhitespaceAndFormattingDoNotBreakMatchingOrEmptyQueries() {
        load(app("微信", "wechat"), app("Alpha\u200bTools", "alpha"));
        assertEquals(Arrays.asList("wechat"), packages("\u200b微\u200d信\ufeff"));
        assertEquals(Arrays.asList("wechat"), packages("\u00a0wei\u2003xin\u202f"));
        assertEquals(Arrays.asList("alpha"), packages("alphatools"));
        for (String empty : Arrays.asList(null, "", " \t\n", "\u200b\u200d\ufeff", "\u00a0\u2003")) {
            assertEquals(index.getAllApps(), index.filter(empty));
        }
    }

    @Test public void emojiSupplementaryHanAndMalformedSurrogatesAreSafe() {
        load(app("🚀 Rocket", "rocket"), app("𠀀", "han"), app("😀", "smile"));
        assertEquals(Arrays.asList("rocket"), packages("🚀"));
        assertEquals(Arrays.asList("han"), packages("𠀀"));
        assertEquals(Arrays.asList("smile"), packages("😀"));
        assertTrue(packages("\ud800").isEmpty());
        assertTrue(packages("\udc00").isEmpty());
    }

    @Test public void pastedHugeAndBoundaryQueriesAreBoundedWithoutPrefixTruncation() {
        load(app("Alpha", "a"));
        assertTrue(index.filter("a".repeat(1_000_000)).isEmpty());
        assertTrue(index.filter(" ".repeat(1_000_000)).isEmpty());
        assertTrue(index.filter("alpha" + "\u200b".repeat(AppIndex.MAX_QUERY_LENGTH)).isEmpty());
        assertEquals(Arrays.asList("a"), packages("alpha" + "\u200b".repeat(AppIndex.MAX_QUERY_LENGTH - 5)));
        assertTrue(index.filter("a".repeat(AppIndex.MAX_QUERY_LENGTH)).isEmpty());
    }

    @Test public void xiaoheRetainsUmlautAndDoesNotGuessUnsupportedSyllables() {
        load(app("女声", "female"), app("怒声", "angry"), app("嗯", "hmm"));
        assertEquals(Arrays.asList("female"), packages("nvug"));
        assertEquals(Arrays.asList("angry"), packages("nuug"));
        assertEquals("", index.getAllApps().stream().filter(a -> a.packageName.equals("hmm"))
            .findFirst().get().shuangpin); // ICU's syllabic n has no Xiaohe sound-code pair.
        assertEquals(Arrays.asList("hmm"), packages("嗯"));
        assertEquals("aa", XiaoheShuangpin.encodeSyllable("ā"));
        assertEquals("ee", XiaoheShuangpin.encodeSyllable("é"));
        assertEquals("oo", XiaoheShuangpin.encodeSyllable("ò"));
        assertEquals("ah", XiaoheShuangpin.encodeSyllable("áng"));
        assertEquals("eg", XiaoheShuangpin.encodeSyllable("ēng"));
        assertEquals("", XiaoheShuangpin.encodeSyllable("invalid"));
    }

    @Test public void bucketsPreserveEveryRankingLevelAndStableEqualKeysAfterReload() {
        AppIndex.AppItem exact = app("wwxb", "exact");
        AppIndex.AppItem prefix = app("wwxb tools", "prefix");
        AppIndex.AppItem chinese = app("微信", "chinese");
        AppIndex.AppItem initials = app("W W X B", "initials");
        AppIndex.AppItem substring = app("A wwxb note", "substring");
        AppIndex.AppItem pkg = app("Other", "pkg.wwxb");
        load(pkg, substring, initials, chinese, prefix, exact);
        assertEquals(Arrays.asList("exact", "prefix", "chinese", "initials", "substring", "pkg.wwxb"),
            packages("wwxb"));
        AppIndex.AppItem first = app("Same", "first");
        AppIndex.AppItem second = app("Same", "second");
        load(first, second);
        for (int i = 0; i < 100; i++) assertEquals(Arrays.asList("first", "second"), packages("same"));
        load(second, first);
        assertEquals(Arrays.asList("second", "first"), packages("same"));
        assertTrue(packages("wwxb").isEmpty());
        List<AppIndex.AppItem> copy = index.filter("same");
        copy.clear();
        assertEquals(2, index.filter("same").size());
        index.replaceApps(new ArrayList<>(), Collections.emptyList());
        assertTrue(index.filter("same").isEmpty());
    }

    @Test public void correctedPhraseSearchKeepsOriginalIcuSortAndSections() {
        AppIndex.AppItem music = app("音乐", "music");
        AppIndex.AppItem map = app("地图", "map");
        load(music, map);
        assertEquals("yin le", music.sortKey);
        assertEquals("de tu", map.sortKey);
        assertEquals('Y', music.sectionChar);
        assertEquals('D', map.sectionChar);
        assertEquals(Arrays.asList(map, music), index.filter(""));
        for (String query : Arrays.asList("yy", "yin yue", "yinyue", "ybyt")) {
            assertEquals(Arrays.asList("music"), packages(query));
        }
        for (String query : Arrays.asList("dt", "di tu", "ditu")) {
            assertEquals(Arrays.asList("map"), packages(query));
        }
    }

    @Test public void searchSortKeepsOldSortKeyOrderWhenOtherSectionAppearsFirstOnHome() {
        AppIndex.AppItem emoji = app("😀", "one.app");
        AppIndex.AppItem alpha = app("Alpha", "two.app");
        load(emoji, alpha);
        assertEquals(Arrays.asList(emoji, alpha), index.getAllApps());
        assertEquals(Arrays.asList("two.app", "one.app"), packages(".app"));
    }

    @Test public void normalizationDoesNotChangeExistingHomeSortTies() {
        AppIndex.AppItem accent = app("École", "accent");
        AppIndex.AppItem ascii = app("Ecole", "ascii");
        load(accent, ascii);
        assertEquals(Arrays.asList(ascii, accent), index.filter(""));
        assertEquals(Arrays.asList("ascii", "accent"), packages("ecole"));
    }
}
