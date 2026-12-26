package com.keithxc.floatingball.home;

import java.text.Normalizer;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.function.Function;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Xiaohe/Flypy sound codes, without shape codes or fuzzy spelling. Layout reference:
 * https://github.com/rime/rime-double-pinyin/blob/master/double_pinyin_flypy.schema.yaml
 * zh/ch/sh = v/i/u; zero initials aa/ee/oo, ai/an/ao/ei/en/er/ou, ang=ah, eng=eg.
 * Canonical ju/qu/xu/yu use jv/qv/xv/yv. Raw Han-Latin preserves ü for nv/lv/lt.
 * Only Han runs are encoded: other letters/numbers remain literal, separators/symbols are omitted.
 * Four common app-label phrases correct ICU's single-character readings; other pronunciations
 * are ICU-selected. No polyphonic expansion, fuzzy matching or non-Xiaohe layouts.
 */
final class XiaoheShuangpin {
    private static final Map<String, Character> FINALS = new HashMap<>();
    private static final Pattern PHRASES = Pattern.compile("音乐|音樂|地图|地圖|银行|銀行|重庆|重慶");
    private static final Map<String, String> PHRASE_PINYIN = new HashMap<>();
    static {
        String[] groups = {"a", "o uo", "e", "i", "u", "v ui", "ai", "ei", "ao", "ou",
            "an", "en", "ang", "eng", "ong iong", "ia ua", "ie", "iao", "iu", "ian",
            "in", "iang uang", "ing uai", "uan van", "un vn", "ue ve"};
        String keys = "aoeiuvdwczjfhgsxpnqmblkryt";
        for (int i = 0; i < groups.length; i++) {
            for (String syllable : groups[i].split(" ")) FINALS.put(syllable, keys.charAt(i));
        }
        PHRASE_PINYIN.put("音乐", "yin yue");
        PHRASE_PINYIN.put("地图", "di tu");
        PHRASE_PINYIN.put("银行", "yin hang");
        PHRASE_PINYIN.put("重庆", "chong qing");
        PHRASE_PINYIN.put("音樂", "yin yue");
        PHRASE_PINYIN.put("地圖", "di tu");
        PHRASE_PINYIN.put("銀行", "yin hang");
        PHRASE_PINYIN.put("重慶", "chong qing");
    }

    private XiaoheShuangpin() { }

    static boolean hasHan(String label) {
        return label.codePoints().anyMatch(c -> Character.UnicodeScript.of(c) == Character.UnicodeScript.HAN);
    }

    static final class SearchKeys {
        static final SearchKeys EMPTY = new SearchKeys("", "");
        final String pinyin;
        final String shuangpin;
        SearchKeys(String pinyin, String shuangpin) { this.pinyin = pinyin; this.shuangpin = shuangpin; }
    }

    static SearchKeys keys(String label, Function<String, String> syllabizer) {
        if (!hasHan(label)) return SearchKeys.EMPTY;
        StringBuilder result = new StringBuilder();
        StringBuilder pinyinWords = new StringBuilder();
        boolean validCode = true;
        for (int offset = 0; offset < label.length();) {
            int c = label.codePointAt(offset);
            if (Character.UnicodeScript.of(c) == Character.UnicodeScript.HAN) {
                int start = offset;
                do {
                    offset += Character.charCount(c);
                    if (offset == label.length()) break;
                    c = label.codePointAt(offset);
                } while (Character.UnicodeScript.of(c) == Character.UnicodeScript.HAN);
                String pinyin = syllables(label.substring(start, offset), syllabizer);
                if (pinyin == null || pinyin.isEmpty()) return SearchKeys.EMPTY;
                if (pinyinWords.length() > 0) pinyinWords.append(' ');
                for (String token : pinyin.trim().split("\\s+")) {
                    pinyinWords.append(AppIndex.normalizeSearch(token)).append(' ');
                    String encoded = encodeSyllable(token);
                    if (encoded.isEmpty()) validCode = false; // Never publish a truncated code.
                    result.append(encoded);
                }
            } else {
                String literal = AppIndex.normalizeSearch(new String(Character.toChars(c)));
                if (Character.isLetterOrDigit(c)) {
                    result.append(literal);
                    pinyinWords.append(literal);
                } else if (!literal.isEmpty() || Character.isWhitespace(c) || Character.isSpaceChar(c)) {
                    pinyinWords.append(' ');
                }
                offset += Character.charCount(c);
            }
        }
        return new SearchKeys(AppIndex.normalizeSearch(pinyinWords.toString()), validCode ? result.toString() : "");
    }

    private static String syllables(String han, Function<String, String> transform) {
        Matcher matcher = PHRASES.matcher(han);
        StringBuilder result = new StringBuilder();
        int offset = 0;
        while (matcher.find()) {
            if (matcher.start() > offset) result.append(transform.apply(han.substring(offset, matcher.start())))
                .append(' ');
            result.append(PHRASE_PINYIN.get(matcher.group())).append(' ');
            offset = matcher.end();
        }
        if (offset < han.length()) result.append(transform.apply(han.substring(offset)));
        return result.toString().trim();
    }

    static String encodeSyllable(String raw) {
        String decomposed = Normalizer.normalize(raw.toLowerCase(Locale.ROOT), Normalizer.Form.NFD)
            .replace("u\u0308", "v");
        String syllable = AppIndex.normalizeSearch(decomposed);
        if (syllable.isEmpty()) return "";
        char initial = syllable.charAt(0);
        if (initial == 'a' || initial == 'e' || initial == 'o') {
            if (syllable.length() == 1) return syllable + syllable;
            if (syllable.equals("ang")) return "ah";
            if (syllable.equals("eng")) return "eg";
            if (syllable.length() == 2 && FINALS.containsKey(syllable)) return syllable;
            if (syllable.equals("er")) return "er";
            return "";
        }
        int initialLength = 1;
        if (syllable.startsWith("zh")) { initial = 'v'; initialLength = 2; }
        else if (syllable.startsWith("ch")) { initial = 'i'; initialLength = 2; }
        else if (syllable.startsWith("sh")) { initial = 'u'; initialLength = 2; }
        else if ("bpmfdtnlgkhjqxrzcswy".indexOf(initial) < 0) return "";
        String ending = syllable.substring(initialLength);
        if (ending.equals("u") && "jqxy".indexOf(initial) >= 0) ending = "v";
        Character code = FINALS.get(ending);
        return code == null ? "" : "" + initial + code;
    }
}
