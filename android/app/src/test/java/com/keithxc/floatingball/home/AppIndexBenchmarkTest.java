package com.keithxc.floatingball.home;

import com.ibm.icu.text.Transliterator;
import com.keithxc.floatingball.bench.BenchmarkEvidence;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.Random;
import org.junit.Test;
import static org.junit.Assert.*;

public class AppIndexBenchmarkTest {
    private static final String[] LABELS = {"照片工具", "计算器", "终端", "文件管理", "绿色工具",
        "女声", "相机", "浏览器", "天气", "备忘录", "Utility Tool", "Android Tool", "Browser Tool",
        "System Tool", "Travel Tool", "Photo Tool", "Music Tool", "Video Tool", "Calendar Tool", "Notes Tool"};

    private static final class Query {
        final String text;
        final int count;
        final String first;
        Query(String text, int count) { this(text, count, null); }
        Query(String text, int count, String first) { this.text = text; this.count = count; this.first = first; }
    }

    private List<Query> queries() {
        return Arrays.asList(new Query("zpgj", 500), new Query("zhao", 500),
            new Query("zhao pian", 500), new Query("zhaopiangongju", 500),
            new Query("vcpmgsjv", 500), new Query("vcpm", 500), new Query("照片", 500),
            new Query("jisuanqi", 500), new Query("jsq", 500), new Query("jisrqi", 500),
            new Query("zhong", 500), new Query("zd", 500), new Query("vsdr", 500),
            new Query("wen jian", 500), new Query("wjgl", 500), new Query("wfjmgrli", 500),
            new Query("lvsegsjv", 500), new Query("nvug", 500), new Query("xlji", 500),
            new Query("lqljqi", 500), new Query("tmqi", 500), new Query("bwwhlu", 500),
            new Query("微信", 1, "com.tencent.mm"), new Query("wx", 1, "com.tencent.mm"),
            new Query("weixin", 1, "com.tencent.mm"), new Query("wwxb", 1, "com.tencent.mm"),
            new Query("utility", 500), new Query("tool", 4999), new Query("photo tool", 500),
            new Query("at", 501), new Query("browser", 500), new Query("notes", 499),
            new Query("工", 1000), new Query("bench.app", 9999), new Query(".", 10000),
            new Query("does-not-exist", 0), new Query("不存在的应用", 0), new Query("zzzzzzzz", 0),
            new Query("bench.app.04242", 1, "bench.app.04242"),
            new Query("终端 4242", 1, "bench.app.04242"),
            new Query("照片工具 4240", 1, "bench.app.04240"),
            new Query("  UTILITY  ", 500), new Query("ｗｗｘｂ", 1, "com.tencent.mm"),
            new Query("wēi xìn", 1, "com.tencent.mm"), new Query("微\u200b信", 1, "com.tencent.mm"),
            new Query("女声", 500), new Query("文件管理", 500), new Query("lv se", 500),
            new Query("calendar tool", 500), new Query("music tool", 500), new Query("video tool", 500),
            new Query("travel tool", 500), new Query("system tool", 500));
    }

    private List<String[]> fixture(int size) {
        List<String[]> inputs = new ArrayList<>(size);
        for (int i = 0; i < size; i++) {
            String label = LABELS[i % LABELS.length] + " " + i;
            String pkg = String.format(Locale.ROOT, "bench.app.%05d", i);
            if (i == 9999) { label = "微信"; pkg = "com.tencent.mm"; }
            inputs.add(new String[] {label, pkg});
        }
        Collections.reverse(inputs);
        return inputs;
    }

    private void populate(AppIndex index, List<String[]> inputs) {
        List<AppIndex.AppItem> items = new ArrayList<>(inputs.size());
        for (String[] input : inputs) items.add(index.createItem(input[0], input[1], null, null, (char) 0));
        index.replaceApps(items, Arrays.asList("com.tencent.mm"));
    }

    private static final class SearchResult { long checksum, nanos; }

    private SearchResult searches(AppIndex index, List<Query> queries, int rounds, long seed) {
        SearchResult result = new SearchResult();
        List<Query> order = new ArrayList<>(queries);
        Random random = new Random(seed);
        for (int round = 0; round < rounds; round++) {
            Collections.shuffle(order, random); // Reproducible diversity, no fixed query-order advantage.
            for (Query query : order) {
                long start = System.nanoTime();
                List<AppIndex.AppItem> hits = index.filter(query.text);
                result.nanos += System.nanoTime() - start;
                assertEquals("Query " + query.text, query.count, hits.size());
                if (query.first != null) assertEquals(query.first, hits.get(0).packageName);
                for (AppIndex.AppItem hit : hits) result.checksum += hit.packageName.hashCode();
            }
        }
        return result;
    }

    @Test public void tenThousandAppsUseRealPinyinAndXiaoheBelowOneMillisecondMean() throws Exception {
        Transliterator host = Transliterator.getInstance(AppIndex.PINYIN_TRANSFORM);
        Transliterator syllables = Transliterator.getInstance(AppIndex.SYLLABLE_TRANSFORM);
        AppIndex warm = new AppIndex(s -> host.transliterate(s).toLowerCase(Locale.ROOT), syllables::transliterate);
        populate(warm, fixture(1000));
        List<String[]> inputs = fixture(10000);
        AppIndex index = new AppIndex(s -> host.transliterate(s).toLowerCase(Locale.ROOT), syllables::transliterate);
        long start = System.nanoTime();
        populate(index, inputs);
        long indexing = System.nanoTime() - start;
        assertEquals(10000, index.getAllApps().size());
        assertEquals(1, index.getPinnedApps().size());
        assertEquals(10000, index.getLetterBuckets().stream()
            .filter(b -> b.letter != AppIndex.SECTION_PINNED).mapToInt(b -> b.apps.size()).sum());
        List<Query> queries = queries();
        SearchResult warmSearch = searches(index, queries, 12, 0x4b445741L);
        SearchResult measuredSearch = searches(index, queries, 24, 0x4b444d45L);
        assertEquals(warmSearch.checksum * 2, measuredSearch.checksum);
        long operations = queries.size() * 24L;
        BenchmarkEvidence.record("Spotlight 10k app index/search",
            "Real ICU4J 78.1; production Han-Latin; Latin-ASCII sorting and Han-Latin syllables for "
            + "canonical Xiaohe Shuangpin. 1,000 warm-up apps; reversed 10,000 unique packages across "
            + "10 Chinese and 10 English label families plus WeChat. " + queries.size()
            + " distinct queries cover spaced/compact Pinyin, initials, Xiaohe, aliases, English, "
            + "Chinese, package, broad 9,999-hit queries, misses and Unicode normalization. Seeded "
            + "shuffled order; 12 warm-up and 24 measured rounds; no cached query results. Counts, "
            + "selected first hits, buckets, pinning and checksum asserted. Index timing includes both "
            + "ICU transforms, item creation and sorting. Search timing covers filter only, including "
            + "normalization and result allocation; checks/traversal are outside timing. Enforces "
            + "<1 ms mean per measured query on this host; individual-query tail latency is not gated. "
            + "Excludes PackageManager, icons, device UI and Android ICU implementation differences.",
            "Index: " + BenchmarkEvidence.timing(indexing, 10000) + ". Search: "
                + BenchmarkEvidence.timing(measuredSearch.nanos, operations) + "; checksum="
                + measuredSearch.checksum + ".");
        assertTrue("10k warmed search mean must stay below 1 ms/query: "
            + BenchmarkEvidence.timing(measuredSearch.nanos, operations),
            measuredSearch.nanos < operations * 1_000_000L);
    }
}
