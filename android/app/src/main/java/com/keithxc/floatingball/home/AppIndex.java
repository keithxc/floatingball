package com.keithxc.floatingball.home;

import android.content.ComponentName;
import android.content.Context;
import android.graphics.drawable.Drawable;
import android.icu.text.Transliterator;
import java.text.Normalizer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.function.Function;

/**
 * Fast installed-application index with native ICU Chinese Pinyin sorting, A-Z Niagara buckets,
 * and prefix/initials/alias matching for LauncherHomeActivity.
 */
public final class AppIndex {
    public static final char SECTION_PINNED = '★';
    public static final char SECTION_OTHER = '#';

    public static final class AppItem {
        public final String label;
        public final String packageName;
        public final ComponentName component;
        public volatile Drawable icon;
        public final char shortcutLetter; // 0 if none
        public final char sectionChar;    // 'A'-'Z' or '#'
        final String labelLower;
        final String labelSearch;
        final String compactLabel;
        final String simplifiedLabel;
        final String sortKey;
        final String initials;
        final String camelInitials;
        final String pinyinInitials;
        final String phoneticInitials;
        final String aliases;
        final String[] aliasTokens;
        final String packageLower;
        final String compactPinyin;
        final String shuangpin;
        final SearchSignature signature;

        AppItem(String label, String packageName, ComponentName component, Drawable icon,
                char shortcutLetter, String aliases, String latinized, XiaoheShuangpin.SearchKeys phonetic,
                String simplified) {
            this.label = label;
            this.packageName = packageName;
            this.component = component;
            this.icon = icon;
            this.shortcutLetter = shortcutLetter;
            this.labelLower = label.toLowerCase(Locale.ROOT);
            this.labelSearch = normalizeSearch(label);
            this.compactLabel = stripSeparators(this.labelSearch);
            this.simplifiedLabel = simplified == null ? "" : simplified;
            this.aliases = aliases;
            this.aliasTokens = aliases.isEmpty() ? new String[0] : aliases.split(" ");
            this.packageLower = packageName.toLowerCase(Locale.ROOT);
            String cleanLatin = sanitizeLatin(latinized);
            this.sortKey = cleanLatin.isEmpty() ? this.labelLower : cleanLatin;
            this.sectionChar = extractSectionChar(this.sortKey);
            this.initials = extractInitials(this.labelSearch);
            this.camelInitials = extractCamelInitials(label);
            this.pinyinInitials = extractInitials(this.sortKey);
            this.compactPinyin = phonetic.pinyin.replace(" ", "");
            this.phoneticInitials = extractInitials(phonetic.pinyin);
            this.shuangpin = phonetic.shuangpin;
            this.signature = SearchSignature.of(labelSearch, compactLabel, simplifiedLabel, sortKey,
                initials, camelInitials, pinyinInitials, phoneticInitials, aliases, packageLower,
                compactPinyin, shuangpin,
                shortcutLetter == 0 ? "" : String.valueOf(Character.toLowerCase(shortcutLetter)));
        }
    }

    public static final class LetterBucket {
        public final char letter;
        public final List<AppItem> apps;

        LetterBucket(char letter, List<AppItem> apps) {
            this.letter = letter;
            this.apps = Collections.unmodifiableList(new ArrayList<>(apps));
        }
    }

    static final String PINYIN_TRANSFORM = "Han-Latin; Latin-ASCII";
    static final String SYLLABLE_TRANSFORM = "Han-Latin";
    /** Reject pasted/unbounded input before normalization or scanning the installed-app index. */
    public static final int MAX_QUERY_LENGTH = 256;
    private final Function<String, String> latinizer;
    private final Function<String, String> syllabizer;
    private final Function<String, String> simplifier;

    public AppIndex() {
        this(AppIndex::toLatinSortKey, AppIndex::toPinyinSyllables, AppCatalogLoader::toSimplifiedHan);
    }

    AppIndex(Function<String, String> latinizer) { this(latinizer, label -> "", label -> ""); }

    AppIndex(Function<String, String> latinizer, Function<String, String> syllabizer) {
        this(latinizer, syllabizer, label -> "");
    }

    AppIndex(Function<String, String> latinizer, Function<String, String> syllabizer,
             Function<String, String> simplifier) {
        this.latinizer = latinizer;
        this.syllabizer = syllabizer;
        this.simplifier = simplifier;
    }

    AppItem createItem(String label, String pkg, ComponentName component, Drawable icon, char shortcut) {
        String simplified = XiaoheShuangpin.hasHan(label) ? normalizeSearch(simplifier.apply(label)) : "";
        return new AppItem(label, pkg, component, icon, shortcut,
            ALIAS_MAP.getOrDefault(pkg, ""), latinizer.apply(label),
            XiaoheShuangpin.keys(label, syllabizer), simplified);
    }

    private static final Map<String, String> ALIAS_MAP = new HashMap<>();
    private static volatile Transliterator hanTransliterator;
    private static volatile Transliterator syllableTransliterator;
    private static boolean syllableTransliteratorTried;
    private static volatile boolean transliteratorTried = false;

    static {
        ALIAS_MAP.put("com.tencent.mm", "wx weixin wechat 微信");
        ALIAS_MAP.put("com.eg.android.AlipayGphone", "zfb alipay 支付宝");
        ALIAS_MAP.put("com.android.chrome", "chrome browser liulanqi 浏览器");
        ALIAS_MAP.put("com.termux", "tm termux terminal shell zsh ssh 终端");
        ALIAS_MAP.put("com.twitter.android", "x twitter tuite 推特");
        ALIAS_MAP.put("com.reddit.frontpage", "reddit");
        ALIAS_MAP.put("com.android.settings", "settings shezhi sheding 设置 設定");
        ALIAS_MAP.put("com.openai.chatgpt", "chatgpt gpt openai ai");
        ALIAS_MAP.put("com.google.android.apps.bard", "gemini bard google ai");
        ALIAS_MAP.put("md.obsidian", "obsidian note bijiben 笔记 筆記");
        ALIAS_MAP.put("com.google.android.youtube", "youtube yt ytb 油管");
        ALIAS_MAP.put("com.google.android.apps.youtube.music", "ytmusic music yinyue 音乐 音樂");
        ALIAS_MAP.put("com.keithxc.deskport.client", "deskport dp remote desktop");
        ALIAS_MAP.put("com.keithxc.deskport.client.debug", "deskport dp remote desktop");
        ALIAS_MAP.put("com.keithxc.silex", "silex note markdown");
        ALIAS_MAP.put("com.keithxc.meho", "meho vpn proxy tailscale mihomo");
        ALIAS_MAP.put("com.keithxc.larum", "larum");
        ALIAS_MAP.put("org.telegram.messenger", "tg telegram dianbao 电报 電報");
        ALIAS_MAP.put("com.sec.android.app.camera", "camera xiangji 相机 相機");
        ALIAS_MAP.put("com.sec.android.gallery3d", "gallery photo xiangce xiangbu 相册 相簿");
        ALIAS_MAP.put("com.sec.android.app.clockpackage", "clock alarm shizhong naozhong 时钟 時鐘 闹钟 鬧鐘");
        ALIAS_MAP.put("com.sec.android.app.popupcalculator", "calc calculator jisuanqi 计算器 計算機");
        ALIAS_MAP.put("com.sec.android.app.myfiles", "files wenjian dangan 文件 檔案");
        ALIAS_MAP.put("com.samsung.android.calendar", "calendar rili 日历 日曆");
        ALIAS_MAP.put("com.samsung.android.dialer", "phone dialer dianhua 电话 電話");
        ALIAS_MAP.put("com.samsung.android.app.contacts", "contacts lianxiren 联系人 聯絡人");
        ALIAS_MAP.put("com.samsung.android.messaging", "sms messages duanxin xunxi 短信 訊息 信息");
        ALIAS_MAP.put("com.instagram.android", "ig ins instagram");
        ALIAS_MAP.put("com.instagram.barcelona", "threads");
        ALIAS_MAP.put("com.x8bit.bitwarden", "bitwarden bw password mima 密码");
        ALIAS_MAP.put("com.android.vending", "play store googleplay 商店");
        ALIAS_MAP.put("com.taobao.taobao", "tb taobao 淘宝");
        ALIAS_MAP.put("com.jingdong.app.mall", "jd jingdong 京东");
        ALIAS_MAP.put("tv.danmaku.bili", "bili bilibili bzhan b站");
        ALIAS_MAP.put("com.xingin.xhs", "xhs xiaohongshu 小红书");
        ALIAS_MAP.put("com.autonavi.minimap", "gd gaode amap map ditu 高德 地图");
        ALIAS_MAP.put("com.google.android.apps.maps", "gmaps maps ditu 谷歌地图");
        ALIAS_MAP.put("com.keithxc.floatingball", "floatingball fb launcher 悬浮球 懸浮球");
    }

    private final List<AppItem> allApps = new ArrayList<>();
    private final List<AppItem> pinnedApps = new ArrayList<>();
    private final List<LetterBucket> buckets = new ArrayList<>();
    private final List<AppItem> searchApps = new ArrayList<>();
    // Scratch links are reused under filter's monitor, never cached query answers.
    private int[] nextMatch = new int[0];
    private final int[] scoreHeads = new int[160];
    private final int[] scoreTails = new int[160];

    public synchronized void loadFast(Context context) {
        loadFast(context, Collections.emptyList());
    }

    public synchronized void loadFast(Context context, List<String> pinnedOrder) {
        Set<String> preloadPkgs = new HashSet<>(pinnedOrder);
        List<AppItem> loaded = AppCatalogLoader.loadItems(context, this, Collections.emptyMap(), preloadPkgs);
        replaceApps(loaded, pinnedOrder);
    }

    public synchronized void updatePinnedOrder(List<String> pinnedOrder) {
        Map<String, AppItem> byPackage = new HashMap<>();
        for (AppItem item : allApps) byPackage.putIfAbsent(item.packageName, item);
        List<AppItem> pinned = new ArrayList<>();
        Set<String> seen = new HashSet<>();
        for (String pkg : pinnedOrder) {
            if (!seen.add(pkg)) continue;
            AppItem item = byPackage.get(pkg);
            if (item != null) pinned.add(item);
        }
        pinnedApps.clear();
        pinnedApps.addAll(pinned);
        rebuildBuckets();
    }

    synchronized void replaceApps(List<AppItem> items, List<String> pinnedOrder) {
        List<AppItem> loaded = new ArrayList<>(items);
        Map<String, AppItem> byPackage = new HashMap<>();
        for (AppItem item : loaded) byPackage.putIfAbsent(item.packageName, item);
        Collections.sort(loaded, (a, b) -> {
            int sa = a.sectionChar == SECTION_OTHER ? 0 : a.sectionChar;
            int sb = b.sectionChar == SECTION_OTHER ? 0 : b.sectionChar;
            if (sa != sb) return Integer.compare(sa, sb);
            int cmp = a.sortKey.compareTo(b.sortKey);
            return cmp != 0 ? cmp : a.labelLower.compareTo(b.labelLower);
        });

        List<AppItem> pinned = new ArrayList<>();
        for (String pkg : pinnedOrder) {
            AppItem item = byPackage.get(pkg);
            if (item != null) {
                pinned.add(item);
            }
        }

        allApps.clear();
        allApps.addAll(loaded);
        searchApps.clear();
        searchApps.addAll(loaded);
        // Match the previous stable score/sortKey comparator, including equal-key input order.
        searchApps.sort((a, b) -> a.sortKey.compareTo(b.sortKey));
        nextMatch = new int[loaded.size()];
        pinnedApps.clear();
        pinnedApps.addAll(pinned);
        rebuildBuckets();
    }

    private void rebuildBuckets() {
        buckets.clear();
        if (!pinnedApps.isEmpty()) {
            buckets.add(new LetterBucket(SECTION_PINNED, new ArrayList<>(pinnedApps)));
        }
        Map<Character, List<AppItem>> grouped = new LinkedHashMap<>();
        for (AppItem item : allApps) {
            List<AppItem> list = grouped.get(item.sectionChar);
            if (list == null) {
                list = new ArrayList<>();
                grouped.put(item.sectionChar, list);
            }
            list.add(item);
        }
        if (grouped.containsKey(SECTION_OTHER)) {
            buckets.add(new LetterBucket(SECTION_OTHER, grouped.get(SECTION_OTHER)));
        }
        for (char c = 'A'; c <= 'Z'; c++) {
            if (grouped.containsKey(c)) {
                buckets.add(new LetterBucket(c, grouped.get(c)));
            }
        }
    }

    public Drawable ensureIcon(Context context, AppItem item) {
        if (item.icon == null) {
            item.icon = AppCatalogLoader.loadIsolatedIcon(context, item.component, item.packageName);
        }
        return AppCatalogLoader.cloneForView(context, item.icon);
    }

    public void hydrateRemainingIcons(Context context) {
        List<AppItem> snapshot = getAllApps();
        for (AppItem item : snapshot) {
            if (Thread.currentThread().isInterrupted()) return;
            if (item.icon == null) {
                ensureIcon(context, item);
            }
        }
    }

    public synchronized List<AppItem> getPinnedApps() {
        return new ArrayList<>(pinnedApps);
    }

    public synchronized List<AppItem> getAllApps() {
        return new ArrayList<>(allApps);
    }

    public synchronized List<LetterBucket> getLetterBuckets() {
        return new ArrayList<>(buckets);
    }

    public synchronized List<AppItem> filter(String rawQuery) {
        return filter(rawQuery, null);
    }

    public synchronized List<AppItem> filter(String rawQuery, Map<String, Integer> launchCounts) {
        if (rawQuery != null && (rawQuery.length() > MAX_QUERY_LENGTH || !validUtf16(rawQuery))) {
            return new ArrayList<>();
        }
        String q = normalizeSearch(rawQuery);
        if (q.isEmpty()) {
            return getAllApps();
        }

        Arrays.fill(scoreHeads, -1);
        // Gboard Chinese Pinyin composing inserts syllable apostrophes (e.g. "me'ho", "wei'xin").
        if (q.indexOf('\'') >= 0 || q.indexOf('\u2019') >= 0) {
            q = q.replace("'", "").replace("\u2019", "").trim();
            if (q.isEmpty()) return getAllApps();
        }
        String compactQuery = q.replace(" ", "");
        String simpQuery = XiaoheShuangpin.hasHan(q) ? normalizeSearch(simplifier.apply(q)) : "";
        String simpCompact = simpQuery.isEmpty() ? "" : simpQuery.replace(" ", "");
        boolean hasAltSimp = !simpCompact.isEmpty() && !simpCompact.equals(compactQuery);
        SearchSignature querySignature = SearchSignature.of(compactQuery);
        SearchSignature simpSignature = hasAltSimp ? SearchSignature.of(simpCompact) : null;
        boolean hasCounts = launchCounts != null && !launchCounts.isEmpty();
        int count = 0;
        for (int i = 0; i < searchApps.size(); i++) {
            AppItem item = searchApps.get(i);
            if (!item.signature.mayContain(querySignature)
                    && (simpSignature == null || !item.signature.mayContain(simpSignature))) {
                continue;
            }
            int score = scoreMatch(item, q, compactQuery, simpQuery, simpCompact);
            if (score > 0) {
                if (hasCounts) {
                    int launches = launchCounts.getOrDefault(item.packageName, 0);
                    if (launches > 0) score = Math.min(scoreHeads.length - 1, score + Math.min(7, launches));
                }
                if (scoreHeads[score] < 0) scoreHeads[score] = i;
                else nextMatch[scoreTails[score]] = i;
                scoreTails[score] = i;
                nextMatch[i] = -1;
                count++;
            }
        }
        List<AppItem> result = new ArrayList<>(count);
        for (int score = scoreHeads.length - 1; score > 0; score--) {
            for (int i = scoreHeads[score]; i >= 0; i = nextMatch[i]) result.add(searchApps.get(i));
        }
        return result;
    }

    static int scoreMatch(AppItem item, String q, String compactQuery) {
        return scoreMatch(item, q, compactQuery, "", "");
    }

    static int scoreMatch(AppItem item, String q, String compactQuery, String simpQuery, String simpCompact) {
        int best = 0;
        if (q.length() == 1 && item.shortcutLetter != 0
            && Character.toLowerCase(item.shortcutLetter) == q.charAt(0)) {
            best = Math.max(best, 115);
        }
        if (item.labelSearch.equals(q) || item.sortKey.equals(q)) {
            best = Math.max(best, 150);
        } else if (item.labelSearch.startsWith(q)) {
            best = Math.max(best, 120);
        } else if (item.sortKey.startsWith(q) || item.compactPinyin.startsWith(compactQuery)) {
            best = Math.max(best, 108);
        } else if (item.initials.startsWith(q) || item.pinyinInitials.startsWith(q)
                || item.phoneticInitials.startsWith(q)
                || (!item.camelInitials.isEmpty() && item.camelInitials.startsWith(compactQuery))) {
            best = Math.max(best, 95);
        } else if (item.labelSearch.contains(q) || item.sortKey.contains(q)
                || item.compactPinyin.contains(compactQuery)) {
            best = Math.max(best, 70);
        }

        if (!item.compactLabel.isEmpty() && !item.compactLabel.equals(item.labelSearch)) {
            if (item.compactLabel.startsWith(compactQuery)) best = Math.max(best, 90);
            else if (item.compactLabel.contains(compactQuery)) best = Math.max(best, 68);
        }

        if (!item.simplifiedLabel.isEmpty()) {
            String targetQ = !simpQuery.isEmpty() ? simpQuery : q;
            if (item.simplifiedLabel.equals(targetQ)) best = Math.max(best, 148);
            else if (item.simplifiedLabel.startsWith(targetQ)) best = Math.max(best, 118);
            else if (item.simplifiedLabel.contains(targetQ)) best = Math.max(best, 69);
        }
        if (!simpQuery.isEmpty() && !simpQuery.equals(q)) {
            if (item.labelSearch.equals(simpQuery)) best = Math.max(best, 148);
            else if (item.labelSearch.startsWith(simpQuery)) best = Math.max(best, 118);
            else if (item.labelSearch.contains(simpQuery)) best = Math.max(best, 69);
        }

        // Xiaohe prefixes rank below full Pinyin prefixes and above initials/substring hits.
        if (compactQuery.length() >= 2 && item.shuangpin.startsWith(compactQuery)) best = Math.max(best, 100);

        if (item.aliasTokens.length > 0) {
            for (String tok : item.aliasTokens) {
                if (tok.equals(q) || (!simpCompact.isEmpty() && tok.equals(simpCompact))) {
                    best = Math.max(best, 140);
                } else if (tok.startsWith(q) || (!simpCompact.isEmpty() && tok.startsWith(simpCompact))) {
                    best = Math.max(best, 110);
                } else if (tok.contains(q) || (!simpCompact.isEmpty() && tok.contains(simpCompact))) {
                    best = Math.max(best, 65);
                }
            }
        }

        if (item.packageLower.contains(q) || (!compactQuery.equals(q) && item.packageLower.contains(compactQuery))) {
            best = Math.max(best, 40);
        }
        return best;
    }

    private static String toLatinSortKey(String label) {
        if (label == null || label.isEmpty()) return "";
        boolean hasNonAscii = false;
        for (int i = 0; i < label.length(); i++) {
            if (label.charAt(i) > 127) {
                hasNonAscii = true;
                break;
            }
        }
        if (!hasNonAscii) return label.toLowerCase(Locale.ROOT);
        Transliterator tr = getHanTransliterator();
        if (tr != null) {
            try {
                synchronized (tr) {
                    return tr.transliterate(label).toLowerCase(Locale.ROOT);
                }
            } catch (Throwable ignored) {
            }
        }
        return label.toLowerCase(Locale.ROOT);
    }

    private static synchronized Transliterator getHanTransliterator() {
        if (!transliteratorTried) {
            transliteratorTried = true;
            try {
                hanTransliterator = Transliterator.getInstance(PINYIN_TRANSFORM);
            } catch (Throwable ignored) {
                hanTransliterator = null;
            }
        }
        return hanTransliterator;
    }

    private static String toPinyinSyllables(String label) {
        Transliterator tr;
        synchronized (AppIndex.class) {
            if (!syllableTransliteratorTried) {
                syllableTransliteratorTried = true;
                try { syllableTransliterator = Transliterator.getInstance(SYLLABLE_TRANSFORM); }
                catch (Throwable ignored) { syllableTransliterator = null; }
            }
            tr = syllableTransliterator;
        }
        if (tr == null) return "";
        try { synchronized (tr) { return tr.transliterate(label); } }
        catch (Throwable ignored) { return ""; }
    }

    /** Compatibility-fold accents/width, ignore formatting controls and collapse Unicode spaces. */
    static String normalizeSearch(String value) {
        if (value == null || value.isEmpty()) return "";
        String folded = Normalizer.normalize(value, Normalizer.Form.NFKD).toLowerCase(Locale.ROOT);
        StringBuilder result = new StringBuilder(folded.length());
        boolean space = false;
        for (int i = 0; i < folded.length();) {
            int c = folded.codePointAt(i);
            i += Character.charCount(c);
            int type = Character.getType(c);
            if (type == Character.FORMAT || type == Character.NON_SPACING_MARK
                    || type == Character.COMBINING_SPACING_MARK || type == Character.ENCLOSING_MARK) continue;
            if (Character.isWhitespace(c) || Character.isSpaceChar(c)) {
                space = result.length() > 0;
            } else {
                if (space) result.append(' ');
                result.appendCodePoint(c);
                space = false;
            }
        }
        return result.toString();
    }

    private static boolean validUtf16(String value) {
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (Character.isHighSurrogate(c)) {
                if (++i == value.length() || !Character.isLowSurrogate(value.charAt(i))) return false;
            } else if (Character.isLowSurrogate(c)) return false;
        }
        return true;
    }

    private static String sanitizeLatin(String s) {
        if (s == null) return "";
        StringBuilder sb = new StringBuilder(s.length());
        boolean lastSpace = false;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                sb.append(c);
                lastSpace = false;
            } else if (Character.isWhitespace(c) || c == '-' || c == '_') {
                if (!lastSpace && sb.length() > 0) {
                    sb.append(' ');
                    lastSpace = true;
                }
            }
        }
        return sb.toString().trim();
    }

    private static char extractSectionChar(String sortKey) {
        if (sortKey == null || sortKey.isEmpty()) return SECTION_OTHER;
        char c = sortKey.charAt(0);
        if (c >= 'a' && c <= 'z') return (char) (c - 'a' + 'A');
        if (c >= 'A' && c <= 'Z') return c;
        return SECTION_OTHER;
    }

    private static String stripSeparators(String normalized) {
        if (normalized == null || normalized.isEmpty()) return "";
        StringBuilder sb = new StringBuilder(normalized.length());
        for (int i = 0; i < normalized.length();) {
            int c = normalized.codePointAt(i);
            i += Character.charCount(c);
            if (c == ' ' || c == '-' || c == '_' || c == '.' || c == '·' || c == '\'' || c == '\u2019') continue;
            sb.appendCodePoint(c);
        }
        return sb.toString();
    }

    /** Extract camelCase / PascalCase initials only when an internal lowercase->uppercase jump exists. */
    private static String extractCamelInitials(String rawLabel) {
        if (rawLabel == null || rawLabel.length() < 2) return "";
        StringBuilder sb = new StringBuilder();
        boolean hasInternalJump = false;
        boolean wordStart = true;
        boolean prevLower = false;
        for (int i = 0; i < rawLabel.length();) {
            int c = rawLabel.codePointAt(i);
            i += Character.charCount(c);
            if (Character.isWhitespace(c) || c == '-' || c == '_' || c == '.' || c == '·') {
                wordStart = true;
                prevLower = false;
                continue;
            }
            boolean isUpper = Character.isUpperCase(c);
            boolean isLower = Character.isLowerCase(c);
            if (wordStart) {
                sb.appendCodePoint(Character.toLowerCase(c));
                wordStart = false;
            } else if (isUpper && prevLower) {
                sb.appendCodePoint(Character.toLowerCase(c));
                hasInternalJump = true;
            }
            prevLower = isLower;
        }
        return hasInternalJump ? sb.toString() : "";
    }

    private static String extractInitials(String s) {
        StringBuilder sb = new StringBuilder();
        boolean takeNext = true;
        for (int i = 0; i < s.length();) {
            int c = s.codePointAt(i);
            i += Character.charCount(c);
            if (Character.isWhitespace(c) || c == '-' || c == '_' || c == '.') {
                takeNext = true;
            } else if (takeNext) {
                sb.appendCodePoint(c);
                takeNext = false;
            }
        }
        return sb.toString();
    }

}
