package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import com.ibm.icu.text.Transliterator;
import java.util.Arrays;
import java.util.Collection;
import java.util.Collections;
import java.util.Locale;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.junit.runners.Parameterized;

/** Independently reported real-label cases; literal expectations do not use the encoder as an oracle. */
@RunWith(Parameterized.class)
public class AppIndexSearchStressTest {
    @Parameterized.Parameters(name = "{index}: {0} -> {1}")
    public static Collection<Object[]> labels() {
        return Arrays.asList(new Object[][] {
            {"微信", "wwxb"}, {"支付宝", "vifubc"}, {"终端", "vsdr"},
            {"照片工具", "vcpmgsjv"}, {"设置", "uevi"}, {"计算器", "jisrqi"},
            {"相机", "xlji"}, {"音乐", "ybyt"}, {"视频", "uipb"},
            {"浏览器", "lqljqi"}, {"地图", "ditu"}, {"备忘录", "bwwhlu"},
            {"日历", "rili"}, {"时钟", "uivs"}, {"天气", "tmqi"},
            {"文件管理", "wfjmgrli"}, {"下载", "xxzd"}, {"录音机", "luybji"},
            {"电话", "dmhx"}, {"短信", "drxb"}, {"相册", "xlce"},
            {"邮件", "yzjm"}, {"闹钟", "ncvs"}, {"笔记本", "bijibf"},
            {"闹铃", "nclk"}, {"女声", "nvug"}, {"绿色", "lvse"},
            {"旅行", "lvxk"}, {"略图", "lttu"}, {"安全", "anqr"},
            {"爱奇艺", "aiqiyi"}, {"二手", "eruz"}, {"鹅鹅", "eeee"},
            {"欧洲", "ouvz"}, {"儿歌", "erge"}, {"微信 Work 2", "wwxbwork2"},
            {"去趣", "qvqv"}, {"学习", "xtxi"}, {"雲端", "yydr"},
            {"银行", "ybhh"}, {"重庆", "isqk"}, {"音樂", "ybyt"},
            {"地圖", "ditu"}, {"銀行", "ybhh"}, {"重慶", "isqk"},
            {"Work微信", "workwwxb"}, {"🚀微信", "wwxb"}, {"微信·Work", "wwxbwork"}
        });
    }

    private final String label;
    private final String code;
    public AppIndexSearchStressTest(String label, String code) { this.label = label; this.code = code; }

    static AppIndex realIndex() {
        Transliterator latin = Transliterator.getInstance(AppIndex.PINYIN_TRANSFORM);
        Transliterator syllables = Transliterator.getInstance(AppIndex.SYLLABLE_TRANSFORM);
        return new AppIndex(s -> latin.transliterate(s).toLowerCase(Locale.ROOT), syllables::transliterate);
    }

    @Test public void realIcuLabelSupportsLiteralFullPinyinInitialsAndXiaohe() {
        AppIndex index = realIndex();
        AppIndex.AppItem item = index.createItem(label, "local.case", null, null, (char) 0);
        AppIndex.AppItem miss = index.createItem("Unrelated", "local.miss", null, null, (char) 0);
        index.replaceApps(Arrays.asList(miss, item), Collections.emptyList());
        assertEquals("Explicit Xiaohe code", code, item.shuangpin);
        for (String query : Arrays.asList(label, item.sortKey, item.compactPinyin,
                item.pinyinInitials, item.phoneticInitials, code, code.substring(0, 2), code.toUpperCase(Locale.ROOT))) {
            assertTrue("Must match " + label + " / " + query, index.filter(query).contains(item));
        }
        assertTrue("Other layout must not be guessed", index.filter("zzzzzzzz").isEmpty());
    }
}
