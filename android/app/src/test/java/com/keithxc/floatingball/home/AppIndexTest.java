package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import com.ibm.icu.text.Transliterator;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.stream.Collectors;
import org.junit.Before;
import org.junit.Test;

public class AppIndexTest {
    private AppIndex index;

    @Before public void setUp() {
        // Real ICU with the exact transformation identifier used by Android production.
        Transliterator host = Transliterator.getInstance(AppIndex.PINYIN_TRANSFORM);
        index = new AppIndex(label -> host.transliterate(label).toLowerCase(Locale.ROOT));
    }

    private AppIndex.AppItem app(String label, String pkg) {
        return index.createItem(label, pkg, null, null, (char) 0);
    }
    private void load(AppIndex.AppItem... apps) {
        index.replaceApps(Arrays.asList(apps), Collections.emptyList());
    }
    private List<String> packages(String query) {
        return index.filter(query).stream().map(a -> a.packageName).collect(Collectors.toList());
    }
    private List<Character> sections() {
        return index.getLetterBuckets().stream().map(b -> b.letter).collect(Collectors.toList());
    }

    @Test public void realIcuPinyinDrivesSortBucketsPrefixAndInitials() {
        AppIndex.AppItem wechat = app("微信", "com.tencent.mm");
        AppIndex.AppItem alipay = app("支付宝", "com.eg.android.AlipayGphone");
        AppIndex.AppItem terminal = app("终端", "com.termux");
        load(terminal, alipay, wechat);
        assertEquals("wei xin", wechat.sortKey);
        assertEquals("wx", wechat.pinyinInitials);
        assertEquals('W', wechat.sectionChar);
        assertEquals('Z', alipay.sectionChar);
        assertEquals(Arrays.asList('W', 'Z'), sections());
        assertEquals(Arrays.asList("com.tencent.mm"), packages("wei"));
        assertEquals(Arrays.asList("com.eg.android.AlipayGphone"), packages("zfb"));
        assertEquals(Arrays.asList("com.termux"), packages("zhong"));
        // A Chinese label absent from aliases still participates through real ICU initials.
        AppIndex.AppItem photo = app("照片工具", "local.photo");
        load(photo);
        assertEquals(Arrays.asList("local.photo"), packages("zpgj"));
        assertEquals(Arrays.asList("local.photo"), packages("zhao"));
    }

    @Test public void exactAliasesOutrankUnrelatedPrefixSubstringAndPackageMatches() {
        load(app("Wxyz", "prefix"), app("微信", "com.tencent.mm"),
            app("Other", "has.wx.package"), app("A wx note", "substring"));
        assertEquals(Arrays.asList("com.tencent.mm", "prefix", "substring", "has.wx.package"), packages("wx"));
        load(app("Tmux", "prefix"), app("终端", "com.termux"), app("Other", "has.tm.package"));
        assertEquals(Arrays.asList("com.termux", "prefix", "has.tm.package"), packages("tm"));
        load(app("Gpt Tools", "prefix"), app("ChatGPT", "com.openai.chatgpt"), app("Other", "has.gpt.package"));
        assertEquals(Arrays.asList("com.openai.chatgpt", "prefix", "has.gpt.package"), packages("gpt"));
        assertEquals(Arrays.asList("com.openai.chatgpt"), packages("openai"));
    }

    @Test public void exactLabelOutranksAliasAndSingleShortcutOutranksInitials() {
        AppIndex.AppItem shortcut = index.createItem("Terminal", "local.term", null, null, 'G');
        load(app("gpt", "exact"), app("ChatGPT", "com.openai.chatgpt"), shortcut,
            app("Global Tools", "initials"));
        assertEquals("exact", packages("gpt").get(0));
        List<String> g = packages("g");
        assertTrue(g.indexOf("local.term") < g.indexOf("com.openai.chatgpt"));
        assertEquals(Arrays.asList("initials"), packages("gt"));
    }

    @Test public void englishInitialsDelimitersCaseAndPackageMatching() {
        load(app("Android Studio", "dev.ide"), app("Foo-Bar_Baz.Qux", "org.example.utility"));
        assertEquals(Arrays.asList("dev.ide"), packages("  ANDR  "));
        assertEquals(Arrays.asList("dev.ide"), packages("as"));
        assertEquals(Arrays.asList("org.example.utility"), packages("fbbq"));
        assertEquals(Arrays.asList("org.example.utility"), packages("EXAMPLE.UTILITY"));
        assertEquals(Arrays.asList("org.example.utility"), packages("bar"));
        assertTrue(packages("not installed").isEmpty());
    }

    @Test public void pinnedOtherAndAlphabetBucketsAreOrderedAndSnapshotsDoNotMutateIndex() {
        AppIndex.AppItem z = app("Zulu", "z");
        AppIndex.AppItem emoji = app("😀", "emoji");
        AppIndex.AppItem a = app("Alpha", "a");
        index.replaceApps(Arrays.asList(z, emoji, a), Arrays.asList("z", "missing", "a"));
        assertEquals(Arrays.asList('★', '#', 'A', 'Z'), sections());
        assertEquals(Arrays.asList(z, a), index.getPinnedApps());
        assertEquals(Arrays.asList(emoji, a, z), index.getAllApps());
        index.getAllApps().clear();
        index.getPinnedApps().clear();
        index.getLetterBuckets().clear();
        assertEquals(3, index.getAllApps().size());
        assertEquals(2, index.getPinnedApps().size());
        assertEquals(4, index.getLetterBuckets().size());
        assertSame(z, index.getLetterBuckets().get(0).apps.get(0));
    }

    @Test public void letterBucketsDefensivelyCopyAndRejectMutation() {
        java.util.ArrayList<AppIndex.AppItem> source = new java.util.ArrayList<>();
        AppIndex.AppItem a = app("Alpha", "a");
        source.add(a);
        AppIndex.LetterBucket bucket = new AppIndex.LetterBucket('A', source);
        source.clear();
        assertEquals(1, bucket.apps.size());
        assertSame(a, bucket.apps.get(0));
        try { bucket.apps.clear(); fail("immutable bucket required"); }
        catch (UnsupportedOperationException expected) { }
    }

    @Test public void nonAsciiAndEmojiLabelsRemainSearchableWithoutBrokenInitials() {
        AppIndex.AppItem accent = app("École", "fr.school");
        AppIndex.AppItem rocket = app("🚀 Rocket", "rocket");
        AppIndex.AppItem emoji = app("😀", "emoji");
        AppIndex.AppItem nonLatin = app("東京", "jp.city");
        load(accent, rocket, emoji, nonLatin);
        assertEquals('E', accent.sectionChar);
        assertEquals('R', rocket.sectionChar);
        assertEquals('#', emoji.sectionChar);
        assertEquals(Arrays.asList("fr.school"), packages("ecole"));
        assertEquals(Arrays.asList("fr.school"), packages("ÉC"));
        assertEquals(Arrays.asList("rocket"), packages("🚀"));
        assertEquals(Arrays.asList("emoji"), packages("😀"));
        assertEquals(Arrays.asList("jp.city"), packages("東京"));
        assertEquals("😀", emoji.initials);
    }

    @Test public void emptyIndexEmptyQueryAndReloadClearOldState() {
        assertTrue(index.filter(null).isEmpty());
        assertTrue(index.filter(" ").isEmpty());
        assertTrue(index.getLetterBuckets().isEmpty());
        load(app("Alpha", "a"), app("Beta", "b"));
        assertEquals(2, index.filter(null).size());
        assertEquals(2, index.filter(" \t").size());
        index.replaceApps(Collections.emptyList(), Arrays.asList("a"));
        assertTrue(index.getAllApps().isEmpty());
        assertTrue(index.getPinnedApps().isEmpty());
        assertTrue(index.getLetterBuckets().isEmpty());
        assertTrue(index.filter("alpha").isEmpty());
    }
}
