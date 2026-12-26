package com.keithxc.floatingball.home;

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.text.InputType;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import com.keithxc.floatingball.home.AppIndex.AppItem;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Pure-OLED standalone launcher UI builders aligned with FloatingBall's clean aesthetic.
 */
final class HomeViews {
    static final int BG_OLED = 0xFF000000;
    static final int SURFACE = 0xFF12151C;
    static final int SURFACE_ALT = 0xFF171C26;
    static final int SURFACE_SEL = 0xFF1A4542;
    static final int SURFACE_MATCH = 0xFF132B42;
    static final int BORDER = 0xFF232936;
    static final int TEAL = 0xFF5EEAD4;
    static final int SKY = 0xFF38BDF8;
    static final int AMBER = 0xFFFBBF24;
    static final int TEXT_MAIN = 0xFFF1F5F9;
    static final int TEXT_SUB = 0xFF8B96A8;

    private HomeViews() {}

    static final class HeaderViews {
        final LinearLayout root;
        final LinearLayout topRow;
        final TextView clockView;
        final TextView dateView;
        final TextView weatherChip;
        final TextView telemetryView;

        HeaderViews(
            LinearLayout root, LinearLayout topRow, TextView clockView, TextView dateView,
            TextView weatherChip, TextView telemetryView
        ) {
            this.root = root;
            this.topRow = topRow;
            this.clockView = clockView;
            this.dateView = dateView;
            this.weatherChip = weatherChip;
            this.telemetryView = telemetryView;
        }
    }

    static final class SearchBarViews {
        final LinearLayout root;
        final EditText editText;
        final TextView metaView;
        final TextView statusHintView;

        SearchBarViews(LinearLayout root, EditText editText, TextView metaView, TextView statusHintView) {
            this.root = root;
            this.editText = editText;
            this.metaView = metaView;
            this.statusHintView = statusHintView;
        }
    }

    interface AppClickHandler {
        void onAppClick(AppItem item);
        void onAppLongClick(View anchor, AppItem item);
    }

    interface SectionHeaderSink {
        void onSectionHeader(char letter, View header, int firstItemIndex, int itemCount);
    }

    private static int dp(Context ctx, float value) {
        return Math.round(value * Math.max(1f, ctx.getResources().getDisplayMetrics().density));
    }

    static HeaderViews buildHeader(
        Context ctx, View.OnClickListener onWeather, View.OnClickListener onReload, View.OnClickListener onSettings
    ) {
        LinearLayout header = new LinearLayout(ctx);
        header.setOrientation(LinearLayout.VERTICAL);
        header.setPadding(dp(ctx, 2), dp(ctx, 1), dp(ctx, 2), dp(ctx, 5));

        LinearLayout topRow = new LinearLayout(ctx);
        topRow.setOrientation(LinearLayout.HORIZONTAL);
        topRow.setGravity(Gravity.CENTER_VERTICAL);

        TextView clockView = new TextView(ctx);
        clockView.setTextColor(TEXT_MAIN);
        clockView.setTextSize(22f);
        clockView.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        topRow.addView(clockView);

        TextView dateView = new TextView(ctx);
        dateView.setTextColor(TEXT_SUB);
        dateView.setTextSize(10.5f);
        dateView.setTypeface(Typeface.MONOSPACE, Typeface.NORMAL);
        dateView.setSingleLine(true);
        dateView.setEllipsize(TextUtils.TruncateAt.END);
        dateView.setPadding(dp(ctx, 7), dp(ctx, 4), dp(ctx, 4), 0);
        topRow.addView(dateView, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView weatherChip = new TextView(ctx);
        weatherChip.setText("⛅ 天气…");
        weatherChip.setTextColor(TEAL);
        weatherChip.setTextSize(10.5f);
        weatherChip.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        weatherChip.setGravity(Gravity.CENTER);
        weatherChip.setSingleLine(true);
        weatherChip.setEllipsize(TextUtils.TruncateAt.END);
        weatherChip.setMaxWidth(dp(ctx, 108));
        weatherChip.setPadding(dp(ctx, 8), 0, dp(ctx, 8), 0);
        weatherChip.setBackground(makeRoundedBg(ctx, SURFACE, BORDER, 14f));
        weatherChip.setOnClickListener(onWeather);
        int btnSize = dp(ctx, 28);
        LinearLayout.LayoutParams wlp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, btnSize);
        wlp.rightMargin = dp(ctx, 5);
        topRow.addView(weatherChip, wlp);

        TextView reloadBtn = makeHeaderIconBtn(ctx, "↻", onReload);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(btnSize, btnSize);
        rlp.rightMargin = dp(ctx, 5);
        topRow.addView(reloadBtn, rlp);

        topRow.addView(makeHeaderIconBtn(ctx, "⚙", onSettings), new LinearLayout.LayoutParams(btnSize, btnSize));
        header.addView(topRow);

        TextView telemetryView = new TextView(ctx);
        telemetryView.setTextColor(TEXT_SUB);
        telemetryView.setTextSize(10f);
        telemetryView.setTypeface(Typeface.MONOSPACE, Typeface.NORMAL);
        telemetryView.setSingleLine(true);
        telemetryView.setEllipsize(TextUtils.TruncateAt.END);
        telemetryView.setPadding(dp(ctx, 1), dp(ctx, 3), dp(ctx, 1), 0);
        header.addView(telemetryView);

        return new HeaderViews(header, topRow, clockView, dateView, weatherChip, telemetryView);
    }

    static void applyTopCutoutFlank(Context ctx, HeaderViews views, int topRowMinHeightPx, boolean flank) {
        if (views == null) return;
        int padH = dp(ctx, flank ? 4 : 2);
        int padTop = flank ? 0 : dp(ctx, 1);
        views.root.setPadding(padH, padTop, padH, dp(ctx, 5));
        views.topRow.setMinimumHeight(flank ? Math.max(dp(ctx, 28), topRowMinHeightPx) : 0);
    }

    static void updateHeaderStatus(Context ctx, HeaderViews views, WeatherClient.Snapshot weather) {
        java.util.Date now = new java.util.Date();
        views.clockView.setText(new java.text.SimpleDateFormat("HH:mm", java.util.Locale.US).format(now));
        views.dateView.setText(new java.text.SimpleDateFormat("MM/dd EEE", java.util.Locale.CHINA).format(now));
        if (weather != null) {
            views.weatherChip.setText(weather.chipText());
            views.weatherChip.setTextColor(TEAL);
        } else {
            String custom = WeatherClient.customCity(ctx);
            views.weatherChip.setText(custom.isEmpty() ? "⛅ 定位天气" : ("⛅ " + custom));
            views.weatherChip.setTextColor(TEXT_SUB);
        }
        views.telemetryView.setText(DeviceStatusReader.buildTelemetryLine(ctx, weather));
    }

    static SearchBarViews buildSearchBar(Context ctx, View.OnClickListener onClearOrFocus) {
        LinearLayout bar = new LinearLayout(ctx);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(ctx, 11), dp(ctx, 1), dp(ctx, 8), dp(ctx, 1));
        bar.setBackground(makeRoundedBg(ctx, SURFACE, BORDER, 19f));

        TextView icon = new TextView(ctx);
        icon.setText("⌕");
        icon.setTextColor(TEXT_SUB);
        icon.setTextSize(16f);
        icon.setPadding(0, 0, dp(ctx, 6), 0);
        bar.addView(icon);

        EditText edit = new EditText(ctx);
        edit.setHint("搜索应用（中/英/拼音/双拼）");
        edit.setHintTextColor(TEXT_SUB);
        edit.setTextColor(TEXT_MAIN);
        edit.setTextSize(13.5f);
        edit.setBackground(null);
        edit.setSingleLine(true);
        edit.setPadding(0, dp(ctx, 6), dp(ctx, 4), dp(ctx, 6));
        // VISIBLE_PASSWORD switches Gboard Chinese Pinyin to direct instant-commit QWERTY so
        // English, Pinyin, initials, and Xiaohe Shuangpin filter on every keystroke at 0ms latency.
        edit.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        edit.setTypeface(Typeface.DEFAULT);
        edit.setImeOptions(EditorInfo.IME_ACTION_SEARCH | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        bar.addView(edit, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView meta = new TextView(ctx);
        meta.setTextSize(10.5f);
        meta.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        meta.setTextColor(TEXT_SUB);
        meta.setPadding(dp(ctx, 8), dp(ctx, 4), dp(ctx, 4), dp(ctx, 4));
        meta.setOnClickListener(onClearOrFocus);
        bar.addView(meta);

        TextView hint = new TextView(ctx);
        hint.setTextSize(10.5f);
        hint.setTextColor(TEXT_SUB);
        hint.setSingleLine(true);
        hint.setEllipsize(TextUtils.TruncateAt.END);
        hint.setPadding(dp(ctx, 3), dp(ctx, 3), dp(ctx, 3), dp(ctx, 2));

        return new SearchBarViews(bar, edit, meta, hint);
    }

    static void applySearchBarUi(
        Context ctx, SearchBarViews views, String query, boolean searchFocused, HomeScrubState scrubState, int count
    ) {
        boolean typing = !query.isEmpty();
        boolean scrubbing = scrubState.isScrubbing();
        boolean located = !scrubbing && scrubState.isScrubSelected() && scrubState.landedLetter() != 0;

        int borderColor = BORDER;
        if (scrubbing && !scrubState.isCancelled()) borderColor = scrubState.isLocked() ? TEAL : SKY;
        else if (located) borderColor = TEAL;
        else if (typing || searchFocused) borderColor = SKY;

        views.root.setBackground(makeRoundedBg(ctx, (typing || searchFocused) ? SURFACE_ALT : SURFACE, borderColor, 19f));

        if (typing) {
            views.metaView.setText(count + "  ✕");
            views.metaView.setTextColor(SKY);
            views.statusHintView.setText(count > 0
                ? ("匹配 " + count + " 个应用 · 回车打开首项 · 长按管理")
                : "无本地匹配 · 回车或点下方搜索网页");
            views.statusHintView.setTextColor(count > 0 ? SKY : TEXT_SUB);
        } else if (scrubbing && scrubState.isCancelled()) {
            views.metaView.setText(count > 0 ? String.valueOf(count) : "");
            views.metaView.setTextColor(TEXT_SUB);
            views.statusHintView.setText("取消定位 · 松手恢复原位置");
            views.statusHintView.setTextColor(TEXT_SUB);
        } else if (scrubbing) {
            int bucketCount = scrubState.activeBucketCount();
            int displayIdx = Math.max(1, Math.min(Math.max(1, bucketCount), scrubState.activeBucketAppIndex() + 1));
            views.metaView.setText(count > 0 ? String.valueOf(count) : "");
            views.metaView.setTextColor(TEXT_SUB);
            views.statusHintView.setText(scrubState.isLocked()
                ? ("已锁定 " + scrubState.scrubLetter() + " · " + displayIdx + "/" + bucketCount + " · 松手定位")
                : (scrubState.scrubLetter() + " · " + displayIdx + "/" + bucketCount + " · 松手定位 · 内拉锁定"));
            views.statusHintView.setTextColor(scrubState.isLocked() ? TEAL : SKY);
        } else if (located) {
            views.metaView.setText(count > 0 ? String.valueOf(count) : "");
            views.metaView.setTextColor(TEXT_SUB);
            views.statusHintView.setText("已定位 " + scrubState.landedLetter()
                + "（" + scrubState.landedBucketCount() + " 个）· 点按打开 · 滑动自由浏览");
            views.statusHintView.setTextColor(TEAL);
        } else {
            views.metaView.setText(count > 0 ? (count + " 应用") : "");
            views.metaView.setTextColor(TEXT_SUB);
            views.statusHintView.setText("左右沿边划动 A-Z 快选 · 长按应用管理");
            views.statusHintView.setTextColor(TEXT_SUB);
        }
    }

    static TextView makeHeaderIconBtn(Context ctx, String icon, View.OnClickListener click) {
        TextView tv = new TextView(ctx);
        tv.setText(icon);
        tv.setTextColor(TEXT_MAIN);
        tv.setTextSize(14f);
        tv.setGravity(Gravity.CENTER);
        tv.setBackground(makeRoundedBg(ctx, SURFACE, BORDER, 15.5f));
        tv.setOnClickListener(click);
        return tv;
    }

    static TextView makeSectionLabel(Context ctx, String title, boolean accent) {
        TextView tv = new TextView(ctx);
        tv.setText(title);
        tv.setTextColor(accent ? TEAL : TEXT_SUB);
        tv.setTextSize(10.5f);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        tv.setPadding(dp(ctx, 3), dp(ctx, 5), dp(ctx, 3), dp(ctx, 3));
        return tv;
    }

    static TextView makeLetterHeader(Context ctx, char letter) {
        TextView tv = new TextView(ctx);
        tv.setText(String.valueOf(letter));
        tv.setTextColor(TEAL);
        tv.setTextSize(11f);
        tv.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tv.setPadding(dp(ctx, 4), dp(ctx, 6), dp(ctx, 4), dp(ctx, 2));
        return tv;
    }

    static View makeGridCell(
        Context ctx, AppItem item, Drawable icon, boolean selected, float heat, AppClickHandler handler
    ) {
        LinearLayout card = new LinearLayout(ctx);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER_HORIZONTAL);
        card.setPadding(dp(ctx, 2), dp(ctx, 5), dp(ctx, 2), dp(ctx, 5));
        card.setTag(packMeta(false, heat));
        card.setBackground(tileBg(ctx, selected, heat));

        LinearLayout iconWell = new LinearLayout(ctx);
        iconWell.setGravity(Gravity.CENTER);
        int wellDim = dp(ctx, 36);
        iconWell.setBackground(makeRoundedBg(ctx, 0x16FFFFFF, 0x22FFFFFF, 10f));
        ImageView iv = new ImageView(ctx);
        iv.setTag("app_icon");
        if (icon != null) iv.setImageDrawable(icon);
        int iconDim = dp(ctx, 28);
        iconWell.addView(iv, new LinearLayout.LayoutParams(iconDim, iconDim));
        card.addView(iconWell, new LinearLayout.LayoutParams(wellDim, wellDim));

        TextView label = new TextView(ctx);
        label.setText(item.label);
        label.setTag("grid_label");
        label.setTextColor(selected ? TEAL : TEXT_MAIN);
        label.setTextSize(10f);
        label.setSingleLine(true);
        label.setEllipsize(TextUtils.TruncateAt.END);
        label.setGravity(Gravity.CENTER);
        label.setPadding(0, dp(ctx, 3), 0, 0);
        card.addView(label);

        card.setOnClickListener(v -> handler.onAppClick(item));
        card.setOnLongClickListener(v -> { handler.onAppLongClick(v, item); return true; });
        return card;
    }

    static View makeListRow(
        Context ctx, AppItem item, Drawable icon, boolean selected, boolean firstMatch,
        float heat, boolean showSubtitle, AppClickHandler handler
    ) {
        LinearLayout row = new LinearLayout(ctx);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(ctx, 7), dp(ctx, 4), dp(ctx, 9), dp(ctx, 4));
        row.setBackground(rowBg(ctx, selected, firstMatch, heat));

        LinearLayout iconWell = new LinearLayout(ctx);
        iconWell.setGravity(Gravity.CENTER);
        int wellDim = dp(ctx, 30);
        iconWell.setBackground(makeRoundedBg(ctx, 0x14FFFFFF, 0x20FFFFFF, 8f));
        ImageView iv = new ImageView(ctx);
        iv.setTag("app_icon");
        if (icon != null) iv.setImageDrawable(icon);
        int iconDim = dp(ctx, 24);
        iconWell.addView(iv, new LinearLayout.LayoutParams(iconDim, iconDim));
        LinearLayout.LayoutParams wlp = new LinearLayout.LayoutParams(wellDim, wellDim);
        wlp.rightMargin = dp(ctx, 9);
        row.addView(iconWell, wlp);

        LinearLayout textCol = new LinearLayout(ctx);
        textCol.setOrientation(LinearLayout.VERTICAL);

        TextView name = new TextView(ctx);
        name.setText(item.label);
        name.setTextColor(TEXT_MAIN);
        name.setTextSize(13f);
        name.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        name.setSingleLine(true);
        name.setEllipsize(TextUtils.TruncateAt.END);
        textCol.addView(name);

        if (showSubtitle) {
            TextView sub = new TextView(ctx);
            sub.setText(item.packageName);
            sub.setTextColor(TEXT_SUB);
            sub.setTextSize(9.5f);
            sub.setSingleLine(true);
            sub.setEllipsize(TextUtils.TruncateAt.END);
            textCol.addView(sub);
        }

        row.addView(textCol, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView rightTag = new TextView(ctx);
        rightTag.setTag("enter_tag");
        row.setTag(packMeta(firstMatch, heat));
        applyRowIndicator(rightTag, selected, firstMatch);
        rightTag.setPadding(dp(ctx, 6), 0, 0, 0);
        row.addView(rightTag);

        row.setOnClickListener(v -> handler.onAppClick(item));
        row.setOnLongClickListener(v -> { handler.onAppLongClick(v, item); return true; });
        return row;
    }

    static void populateIconGrid(
        Context ctx, LinearLayout container, AppIndex index, List<AppItem> items, Map<String, Integer> launchCounts,
        int baseIndex, int selectedIndex, List<View> outSelectable, AppClickHandler handler
    ) {
        int cols = 5;
        int maxCount = FrequencyTint.maxCount(launchCounts);
        LinearLayout row = null;
        int gap = dp(ctx, 4);
        for (int i = 0; i < items.size(); i++) {
            if (i % cols == 0) {
                row = new LinearLayout(ctx);
                row.setOrientation(LinearLayout.HORIZONTAL);
                LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
                );
                rlp.bottomMargin = gap;
                container.addView(row, rlp);
            }
            AppItem item = items.get(i);
            float heat = heatFor(item, launchCounts, maxCount);
            View cell = makeGridCell(ctx, item, index.ensureIcon(ctx, item), (baseIndex + i) == selectedIndex, heat, handler);
            LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            clp.leftMargin = (i % cols == 0) ? 0 : gap / 2;
            clp.rightMargin = (i % cols == cols - 1) ? 0 : gap / 2;
            row.addView(cell, clp);
            outSelectable.add(cell);
        }
        if (row != null && items.size() % cols != 0) {
            for (int j = 0; j < cols - (items.size() % cols); j++) {
                row.addView(new View(ctx), new LinearLayout.LayoutParams(0, 1, 1f));
            }
        }
    }

    static void populateCompactList(
        Context ctx, LinearLayout container, AppIndex index, List<AppItem> items, Map<String, Integer> launchCounts,
        int baseIndex, int selectedIndex, boolean highlightFirst, List<View> outSelectable, AppClickHandler handler
    ) {
        int maxCount = FrequencyTint.maxCount(launchCounts);
        int gap = dp(ctx, 3);
        for (int i = 0; i < items.size(); i++) {
            AppItem item = items.get(i);
            boolean first = highlightFirst && i == 0;
            float heat = heatFor(item, launchCounts, maxCount);
            View rowView = makeListRow(ctx, item, index.ensureIcon(ctx, item), (baseIndex + i) == selectedIndex,
                first, heat, true, handler);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
            );
            lp.bottomMargin = gap;
            container.addView(rowView, lp);
            outSelectable.add(rowView);
        }
    }

    static void populateSectionedCompactList(
        Context ctx, LinearLayout container, AppIndex index, List<AppItem> items, Map<String, Integer> launchCounts,
        int baseIndex, int selectedIndex, List<View> outSelectable,
        SectionHeaderSink sectionSink, AppClickHandler handler
    ) {
        Map<String, Integer> labelFreq = new HashMap<>();
        for (AppItem item : items) {
            labelFreq.put(item.labelLower, labelFreq.getOrDefault(item.labelLower, 0) + 1);
        }
        int maxCount = FrequencyTint.maxCount(launchCounts);
        int gap = dp(ctx, 3);
        int i = 0;
        while (i < items.size()) {
            char section = items.get(i).sectionChar;
            int end = i + 1;
            while (end < items.size() && items.get(end).sectionChar == section) end++;
            TextView header = makeLetterHeader(ctx, section);
            container.addView(header);
            if (sectionSink != null) {
                sectionSink.onSectionHeader(section, header, baseIndex + i, end - i);
            }
            for (int j = i; j < end; j++) {
                AppItem item = items.get(j);
                boolean dupLabel = labelFreq.getOrDefault(item.labelLower, 0) > 1;
                float heat = heatFor(item, launchCounts, maxCount);
                View rowView = makeListRow(ctx, item, index.ensureIcon(ctx, item), (baseIndex + j) == selectedIndex,
                    false, heat, dupLabel, handler);
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
                );
                lp.bottomMargin = gap;
                container.addView(rowView, lp);
                outSelectable.add(rowView);
            }
            i = end;
        }
    }

    static void refreshIconsInPlace(Context ctx, List<AppItem> items, List<View> views) {
        int n = Math.min(items.size(), views.size());
        for (int i = 0; i < n; i++) {
            Drawable icon = items.get(i).icon;
            if (icon == null) continue;
            ImageView iv = views.get(i).findViewWithTag("app_icon");
            if (iv != null && iv.getDrawable() == null) {
                iv.setImageDrawable(AppCatalogLoader.cloneForView(ctx, icon));
            }
        }
    }

    static View makeWebSearchRow(Context ctx, String query, View.OnClickListener click) {
        LinearLayout webRow = new LinearLayout(ctx);
        webRow.setOrientation(LinearLayout.HORIZONTAL);
        webRow.setGravity(Gravity.CENTER_VERTICAL);
        webRow.setPadding(dp(ctx, 16), dp(ctx, 14), dp(ctx, 16), dp(ctx, 14));
        webRow.setBackground(makeRoundedBg(ctx, SURFACE_MATCH, SKY, 14f));

        TextView tv = new TextView(ctx);
        tv.setText("在 Google 搜索 \"" + query + "\"   ⏎");
        tv.setTextColor(TEXT_MAIN);
        tv.setTextSize(15f);
        webRow.addView(tv);
        webRow.setOnClickListener(click);
        return webRow;
    }

    static void setSelected(View view, boolean selected) {
        Context ctx = view.getContext();
        int meta = view.getTag() instanceof Integer ? (Integer) view.getTag() : 0;
        float heat = unpackHeat(meta);
        TextView label = view.findViewWithTag("grid_label");
        if (label != null) {
            view.setBackground(tileBg(ctx, selected, heat));
            label.setTextColor(selected ? TEAL : TEXT_MAIN);
            return;
        }
        TextView tag = view.findViewWithTag("enter_tag");
        boolean firstMatch = (meta & 1) != 0;
        view.setBackground(rowBg(ctx, selected, firstMatch, heat));
        if (tag != null) applyRowIndicator(tag, selected, firstMatch);
    }

    private static float heatFor(AppItem item, Map<String, Integer> launchCounts, int maxCount) {
        if (launchCounts == null || item == null) return 0f;
        return FrequencyTint.heat(launchCounts.getOrDefault(item.packageName, 0), maxCount);
    }

    private static int packMeta(boolean firstMatch, float heat) {
        int heatByte = Math.max(0, Math.min(255, Math.round(heat * 255f)));
        return (heatByte << 1) | (firstMatch ? 1 : 0);
    }

    private static float unpackHeat(int meta) {
        return ((meta >>> 1) & 0xFF) / 255f;
    }

    private static void applyRowIndicator(TextView tag, boolean selected, boolean firstMatch) {
        if (selected || firstMatch) {
            tag.setVisibility(View.VISIBLE);
            tag.setText("⏎");
            tag.setTextColor(selected ? TEAL : SKY);
            tag.setTextSize(16f);
            tag.setTypeface(Typeface.DEFAULT_BOLD);
        } else {
            tag.setVisibility(View.INVISIBLE);
            tag.setText("⏎");
        }
    }

    private static GradientDrawable tileBg(Context ctx, boolean selected, float heat) {
        if (selected) return makeRoundedBg(ctx, SURFACE_SEL, TEAL, 10f);
        return makeRoundedBg(ctx, FrequencyTint.fillColor(heat), FrequencyTint.borderColor(heat), 10f);
    }

    private static GradientDrawable rowBg(Context ctx, boolean selected, boolean firstMatch, float heat) {
        if (selected) return makeRoundedBg(ctx, SURFACE_SEL, TEAL, 10f);
        if (firstMatch) return makeRoundedBg(ctx, SURFACE_MATCH, SKY, 10f);
        return makeRoundedBg(ctx, FrequencyTint.fillColor(heat), FrequencyTint.borderColor(heat), 10f);
    }

    static GradientDrawable makeRoundedBg(Context ctx, int fill, int stroke, float radiusDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(radiusDp * Math.max(1f, ctx.getResources().getDisplayMetrics().density));
        d.setStroke(Math.max(1, Math.round(0.75f * ctx.getResources().getDisplayMetrics().density)), stroke);
        return d;
    }
}
