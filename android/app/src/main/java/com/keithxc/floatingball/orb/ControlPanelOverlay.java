package com.keithxc.floatingball.orb;

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraManager;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import com.keithxc.floatingball.core.FbSpecGen;
import com.keithxc.floatingball.home.DeviceStatusReader;
import com.keithxc.floatingball.home.WeatherClient;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Floating Control Center mirroring desktop FloatingBall's PC SystemPopover Bento layout:
 * - Header: Left status/power pill + Right circular liquid-glass icon buttons (Notif, Capsule, Settings, Lock, Close)
 * - Upper Bento Split (56% / 44%):
 *     Left: Unified bentoGroup card with 5 circular jewel-orb connectivity/hardware rows
 *     Right: Top wide action card (Screenshot) + Dual tall slender vertical CapsuleSliders (Brightness & Volume)
 * - Bottom: Compact PC-style Media & Telemetry card with circular media buttons
 */
public final class ControlPanelOverlay extends FrameLayout {
    public interface Listener {
        void onDismissRequested();
        void onOpenSettings();
        void onToggleTuck();
        void onTakeScreenshot();
        void onOpenNotifications();
        void onOpenQuickSettings();
        void onOpenRecents();
        void onGoBack();
        void onLockScreen();
        void onOpenWifiPanel();
        void onOpenBluetoothSettings();
        void onRequestWriteSettings();
    }

    private static final int SHELL_BG = FbSpecGen.COLOR_SHELL_BG;
    private static final int SHELL_BORDER = FbSpecGen.COLOR_SHELL_BORDER;
    private static final int BENTO_BG = FbSpecGen.COLOR_BENTO_BG;
    private static final int BENTO_BORDER = FbSpecGen.COLOR_BENTO_BORDER;
    private static final int TEXT_PRIMARY = FbSpecGen.COLOR_TEXT_PRIMARY;
    private static final int TEXT_SUB = FbSpecGen.COLOR_TEXT_SUB;

    private final Listener listener;
    private final float dp;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final CameraManager cameraManager;
    private final AudioManager audioManager;
    private String torchCameraId;
    private boolean torchOn = false;
    private boolean torchCallbackRegistered = false;
    private boolean volumeMuted = false;
    private int lastNonZeroVolPct = 40;

    private LinearLayout cardContainer;
    private CircleIconView torchOrb;
    private TextView torchSub;
    private CircleIconView rotateOrb;
    private TextView rotateSub;
    private CapsuleSliderView volumeSlider;

    private final CameraManager.TorchCallback torchCallback = new CameraManager.TorchCallback() {
        @Override public void onTorchModeChanged(String cameraId, boolean enabled) {
            if (cameraId != null && cameraId.equals(torchCameraId)) {
                torchOn = enabled;
                handler.post(() -> syncTorchRow());
            }
        }
    };

    public ControlPanelOverlay(Context context, Listener listener, boolean orbTucked) {
        super(context);
        this.listener = listener;
        this.dp = Math.max(1f, context.getResources().getDisplayMetrics().density);
        this.cameraManager = (CameraManager) context.getSystemService(Context.CAMERA_SERVICE);
        this.audioManager = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        this.torchCameraId = findFlashCameraId();
        setFocusable(true);
        setFocusableInTouchMode(true);
        setBackgroundColor(0x9E04070D);
        buildContent(orbTucked);
        registerTorchCallback();
        requestFocus();
    }

    public void cleanup() {
        if (cameraManager != null && torchCallbackRegistered) {
            try { cameraManager.unregisterTorchCallback(torchCallback); }
            catch (Throwable ignored) {}
            torchCallbackRegistered = false;
        }
    }

    @Override public boolean onTouchEvent(MotionEvent ev) {
        if (ev.getActionMasked() == MotionEvent.ACTION_UP) {
            if (cardContainer == null
                || ev.getX() < cardContainer.getLeft()
                || ev.getX() > cardContainer.getRight()
                || ev.getY() < cardContainer.getTop()
                || ev.getY() > cardContainer.getBottom()) {
                listener.onDismissRequested();
            }
        }
        return true;
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_UP) {
            listener.onDismissRequested();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    private void buildContent(boolean orbTucked) {
        Context ctx = getContext();
        OrbStatusReader.Snapshot st = OrbStatusReader.read(ctx);
        WeatherClient.Snapshot weather = WeatherClient.cached(ctx);
        this.volumeMuted = st.volumeMuted;
        if (st.volumePct > 0) this.lastNonZeroVolPct = st.volumePct;

        int cardW = Math.min(Math.round(FbSpecGen.CC_PHONE_CARD_WIDTH_DP * dp), ctx.getResources().getDisplayMetrics().widthPixels - Math.round(24f * dp));
        LinearLayout card = new LinearLayout(ctx);
        cardContainer = card;
        card.setOrientation(LinearLayout.VERTICAL);
        card.setClickable(true);
        int pad = Math.round(10f * dp);
        card.setPadding(pad, pad, pad, pad);
        card.setBackground(rounded(SHELL_BG, SHELL_BORDER, 20f * dp));

        FrameLayout.LayoutParams cardLp = new FrameLayout.LayoutParams(cardW, ViewGroup.LayoutParams.WRAP_CONTENT);
        cardLp.gravity = Gravity.CENTER;
        addView(card, cardLp);

        buildHeader(card, st, weather, orbTucked);
        buildUpperBento(card, st);
        buildMediaCard(card, weather);
    }

    /** Exact PC AdaptiveHeaderLayout: Left status/power pill + Right circular glass utility buttons. */
    private void buildHeader(LinearLayout card, OrbStatusReader.Snapshot st, WeatherClient.Snapshot weather, boolean orbTucked) {
        Context ctx = getContext();
        LinearLayout row = new LinearLayout(ctx);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);

        // Left Power / Clock Pill
        TextView pill = new TextView(ctx);
        StringBuilder sb = new StringBuilder();
        sb.append(new SimpleDateFormat("HH:mm", Locale.US).format(new Date()));
        sb.append(" · ");
        sb.append(st.charging ? "⚡" : "🔋").append(st.batteryPct).append('%');
        if (weather != null) sb.append(" · ").append(weather.tempC).append("°");
        pill.setText(sb.toString());
        pill.setTextColor(st.charging ? 0xFF6EDBA0 : TEXT_PRIMARY);
        pill.setTextSize(11f);
        pill.setTypeface(Typeface.SANS_SERIF, Typeface.BOLD);
        pill.setSingleLine(true);
        pill.setEllipsize(TextUtils.TruncateAt.END);
        pill.setGravity(Gravity.CENTER_VERTICAL);
        pill.setPadding(Math.round(10f * dp), Math.round(5f * dp), Math.round(10f * dp), Math.round(5f * dp));
        pill.setBackground(rounded(0x14FFFFFF, 0x24FFFFFF, 15f * dp));
        row.addView(pill, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, Math.round(30f * dp)));

        row.addView(new View(ctx), new LinearLayout.LayoutParams(0, 1, 1f));

        // Right circular glass buttons matching PC order & tones
        int btnDim = Math.round(30f * dp);
        int gap = Math.round(4f * dp);
        addHeaderBtn(row, OrbIconPainter.ICON_NOTIFICATIONS, 0x16FFFFFF, 0x24FFFFFF, 0xFFE2E8F0, btnDim, gap, v -> listener.onOpenNotifications());
        addHeaderBtn(row, OrbIconPainter.ICON_CAPSULE,
            orbTucked ? 0x3838BDF8 : 0x16FFFFFF, orbTucked ? 0x807DD3FC : 0x24FFFFFF,
            orbTucked ? 0xFF7DD3FC : 0xFFE2E8F0, btnDim, gap, v -> listener.onToggleTuck());
        addHeaderBtn(row, OrbIconPainter.ICON_ORB, 0x2638BDF8, 0x707DD3FC, 0xFF7DD3FC, btnDim, gap, v -> listener.onOpenSettings());
        addHeaderBtn(row, OrbIconPainter.ICON_LOCK, 0x28F43F5E, 0x78FB7185, 0xFFFDA4AF, btnDim, gap, v -> listener.onLockScreen());
        addHeaderBtn(row, OrbIconPainter.ICON_CLOSE, 0x16FFFFFF, 0x24FFFFFF, 0xFFCBD5E1, btnDim, 0, v -> listener.onDismissRequested());

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = Math.round(8f * dp);
        card.addView(row, lp);
    }

    private void addHeaderBtn(
        LinearLayout row, String iconId, int fill, int rim, int fg, int dim, int rightGap, OnClickListener click
    ) {
        CircleIconView btn = new CircleIconView(getContext(), iconId, fill, rim, fg, 14f * dp);
        btn.setOnClickListener(click);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dim, dim);
        lp.rightMargin = rightGap;
        row.addView(btn, lp);
    }

    /** Exact PC BentoLayout (56% Left Connectivity Card | 44% Right Top Card + Dual Vertical CapsuleSliders). */
    private void buildUpperBento(LinearLayout card, OrbStatusReader.Snapshot st) {
        Context ctx = getContext();
        int bentoGap = Math.round(8f * dp);
        int rowH = Math.round(39f * dp);
        int connPadV = Math.round(6f * dp);
        int bentoH = rowH * 5 + connPadV * 2;

        LinearLayout split = new LinearLayout(ctx);
        split.setOrientation(LinearLayout.HORIZONTAL);

        // ---- Left 56%: Unified Connectivity & Device Toggle Bento Card ----
        LinearLayout connCard = new LinearLayout(ctx);
        connCard.setOrientation(LinearLayout.VERTICAL);
        connCard.setPadding(Math.round(7f * dp), connPadV, Math.round(7f * dp), connPadV);
        connCard.setBackground(rounded(BENTO_BG, BENTO_BORDER, 16f * dp));

        connCard.addView(makeConnRow(
            "Wi-Fi", st.wifiConnected ? "已连接" : (st.networkConnected ? "移动网络" : "未连接"),
            OrbIconPainter.ICON_WIFI,
            st.wifiConnected ? 0x423898FF : 0x14FFFFFF,
            st.wifiConnected ? 0x907CC8FF : 0x24FFFFFF,
            st.wifiConnected ? 0xFFBAE6FD : 0xFF94A3B8,
            true, rowH, v -> listener.onOpenWifiPanel()
        ));
        connCard.addView(makeConnRow(
            "蓝牙", "设备与连接",
            OrbIconPainter.ICON_BLUETOOTH,
            0x363898FF, 0x707CC8FF, 0xFFBAE6FD,
            true, rowH, v -> listener.onOpenBluetoothSettings()
        ));

        LinearLayout torchRow = makeConnRow(
            "手电筒", torchOn ? "已开启" : "已关闭",
            OrbIconPainter.ICON_TORCH,
            torchOn ? 0x48F59E0B : 0x14FFFFFF,
            torchOn ? 0x98FBBF24 : 0x24FFFFFF,
            torchOn ? 0xFFFDE68A : 0xFF94A3B8,
            false, rowH, v -> toggleTorch()
        );
        torchOrb = (CircleIconView) torchRow.getChildAt(0);
        torchSub = (TextView) ((LinearLayout) torchRow.getChildAt(1)).getChildAt(1);
        connCard.addView(torchRow);

        LinearLayout rotRow = makeConnRow(
            "自动旋转", st.autoRotate ? "已开启" : "已关闭",
            OrbIconPainter.ICON_ROTATE,
            st.autoRotate ? 0x4034D399 : 0x14FFFFFF,
            st.autoRotate ? 0x906EE7B7 : 0x24FFFFFF,
            st.autoRotate ? 0xFFA7F3D0 : 0xFF94A3B8,
            false, rowH, v -> toggleAutoRotate()
        );
        rotateOrb = (CircleIconView) rotRow.getChildAt(0);
        rotateSub = (TextView) ((LinearLayout) rotRow.getChildAt(1)).getChildAt(1);
        connCard.addView(rotRow);

        connCard.addView(makeConnRow(
            "快捷面板", "系统控制栏",
            OrbIconPainter.ICON_QUICK_SETTINGS,
            0x14FFFFFF, 0x24FFFFFF, 0xFFCBD5E1,
            true, rowH, v -> listener.onOpenQuickSettings()
        ));

        LinearLayout.LayoutParams leftLp = new LinearLayout.LayoutParams(0, bentoH, FbSpecGen.CC_LEFT_WEIGHT);
        leftLp.rightMargin = bentoGap;
        split.addView(connCard, leftLp);

        // ---- Right 44%: Top Wide Action Card (Screenshot) + Dual Tall Vertical CapsuleSliders ----
        LinearLayout rightCol = new LinearLayout(ctx);
        rightCol.setOrientation(LinearLayout.VERTICAL);

        int topCardH = Math.round(46f * dp);
        LinearLayout shotCard = new LinearLayout(ctx);
        shotCard.setOrientation(LinearLayout.HORIZONTAL);
        shotCard.setGravity(Gravity.CENTER_VERTICAL);
        shotCard.setPadding(Math.round(8f * dp), Math.round(6f * dp), Math.round(8f * dp), Math.round(6f * dp));
        shotCard.setBackground(rounded(0x2038BDF8, 0x507DD3FC, 16f * dp));
        shotCard.setOnClickListener(v -> listener.onTakeScreenshot());

        CircleIconView shotBadge = new CircleIconView(ctx, OrbIconPainter.ICON_SCREENSHOT,
            0x3E38BDF8, 0x887DD3FC, 0xFFE0F2FE, 14f * dp);
        int badgeDim = Math.round(28f * dp);
        LinearLayout.LayoutParams sbLp = new LinearLayout.LayoutParams(badgeDim, badgeDim);
        sbLp.rightMargin = Math.round(7f * dp);
        shotCard.addView(shotBadge, sbLp);

        LinearLayout shotText = new LinearLayout(ctx);
        shotText.setOrientation(LinearLayout.VERTICAL);
        TextView shotTitle = new TextView(ctx);
        shotTitle.setText("一键截屏");
        shotTitle.setTextColor(TEXT_PRIMARY);
        shotTitle.setTextSize(11.5f);
        shotTitle.setTypeface(Typeface.SANS_SERIF, Typeface.BOLD);
        shotTitle.setSingleLine(true);
        TextView shotSub = new TextView(ctx);
        shotSub.setText("无球体入镜");
        shotSub.setTextColor(0xC0BAE6FD);
        shotSub.setTextSize(9.2f);
        shotSub.setSingleLine(true);
        shotText.addView(shotTitle);
        shotText.addView(shotSub);
        shotCard.addView(shotText, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        LinearLayout.LayoutParams topLp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, topCardH);
        topLp.bottomMargin = bentoGap;
        rightCol.addView(shotCard, topLp);

        // Dual tall vertical liquid-glass CapsuleSliders matching PC buildHomeSliders()
        LinearLayout slidersRow = new LinearLayout(ctx);
        slidersRow.setOrientation(LinearLayout.HORIZONTAL);

        CapsuleSliderView brightnessSlider = new CapsuleSliderView(
            ctx, OrbIconPainter.ICON_SUN, 0xE8EEF8, 0xFFFDE68A, st.brightnessPct,
            new CapsuleSliderView.Listener() {
                @Override public void onValueChanged(int percent) {
                    if (!Settings.System.canWrite(ctx)) {
                        listener.onRequestWriteSettings();
                        return;
                    }
                    OrbStatusReader.writeBrightnessPct(ctx, percent);
                }
                @Override public void onBottomIconTapped() {}
            }
        );
        LinearLayout.LayoutParams bLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        bLp.rightMargin = Math.round(7f * dp);
        slidersRow.addView(brightnessSlider, bLp);

        volumeSlider = new CapsuleSliderView(
            ctx, st.volumeMuted ? OrbIconPainter.ICON_VOLUME_MUTE : OrbIconPainter.ICON_VOLUME,
            0x7CC8FF, 0xFFBAE6FD, st.volumePct,
            new CapsuleSliderView.Listener() {
                @Override public void onValueChanged(int percent) {
                    applyMediaVolume(percent);
                }
                @Override public void onBottomIconTapped() {
                    toggleMediaMute();
                }
            }
        );
        volumeSlider.setVisualState(st.volumePct, st.volumeMuted,
            st.volumeMuted ? OrbIconPainter.ICON_VOLUME_MUTE : OrbIconPainter.ICON_VOLUME);
        slidersRow.addView(volumeSlider, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));

        rightCol.addView(slidersRow, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        split.addView(rightCol, new LinearLayout.LayoutParams(0, bentoH, FbSpecGen.CC_RIGHT_WEIGHT));

        LinearLayout.LayoutParams splitLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        splitLp.bottomMargin = bentoGap;
        card.addView(split, splitLp);
    }

    private LinearLayout makeConnRow(
        String title, String sub, String iconId,
        int orbBg, int orbRim, int orbFg,
        boolean showChevron, int heightPx, OnClickListener click
    ) {
        Context ctx = getContext();
        LinearLayout row = new LinearLayout(ctx);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(Math.round(2f * dp), 0, Math.round(2f * dp), 0);
        row.setOnClickListener(click);
        row.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, heightPx));

        int orbDim = Math.round(28f * dp);
        CircleIconView orb = new CircleIconView(ctx, iconId, orbBg, orbRim, orbFg, 14f * dp);
        LinearLayout.LayoutParams orbLp = new LinearLayout.LayoutParams(orbDim, orbDim);
        orbLp.rightMargin = Math.round(7f * dp);
        row.addView(orb, orbLp);

        LinearLayout textCol = new LinearLayout(ctx);
        textCol.setOrientation(LinearLayout.VERTICAL);
        TextView tLbl = new TextView(ctx);
        tLbl.setText(title);
        tLbl.setTextColor(TEXT_PRIMARY);
        tLbl.setTextSize(11.5f);
        tLbl.setTypeface(Typeface.SANS_SERIF, Typeface.BOLD);
        tLbl.setSingleLine(true);
        TextView sLbl = new TextView(ctx);
        sLbl.setText(sub);
        sLbl.setTextColor(TEXT_SUB);
        sLbl.setTextSize(9.2f);
        sLbl.setSingleLine(true);
        sLbl.setEllipsize(TextUtils.TruncateAt.END);
        textCol.addView(tLbl);
        textCol.addView(sLbl);
        row.addView(textCol, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        if (showChevron) {
            CircleIconView chev = new CircleIconView(ctx, OrbIconPainter.ICON_CHEVRON_RIGHT,
                0x00000000, 0x00000000, 0x8CE2E8F0, 12f * dp);
            int cDim = Math.round(16f * dp);
            row.addView(chev, new LinearLayout.LayoutParams(cDim, cDim));
        }
        return row;
    }

    /** Exact PC buildMediaCard() style bottom card: blue music orb + live telemetry + 3 circular media buttons. */
    private void buildMediaCard(LinearLayout card, WeatherClient.Snapshot weather) {
        Context ctx = getContext();
        LinearLayout media = new LinearLayout(ctx);
        media.setOrientation(LinearLayout.HORIZONTAL);
        media.setGravity(Gravity.CENTER_VERTICAL);
        media.setPadding(Math.round(9f * dp), Math.round(7f * dp), Math.round(9f * dp), Math.round(7f * dp));
        media.setBackground(rounded(BENTO_BG, BENTO_BORDER, 16f * dp));

        int artDim = Math.round(32f * dp);
        CircleIconView artBadge = new CircleIconView(ctx, OrbIconPainter.ICON_MUSIC,
            0x4B3B82F6, 0x6893C5FD, 0xFFBAE6FD, 15f * dp);
        LinearLayout.LayoutParams artLp = new LinearLayout.LayoutParams(artDim, artDim);
        artLp.rightMargin = Math.round(8f * dp);
        media.addView(artBadge, artLp);

        LinearLayout mText = new LinearLayout(ctx);
        mText.setOrientation(LinearLayout.VERTICAL);
        TextView mTitle = new TextView(ctx);
        mTitle.setText("媒体与状态");
        mTitle.setTextColor(TEXT_PRIMARY);
        mTitle.setTextSize(11.5f);
        mTitle.setTypeface(Typeface.SANS_SERIF, Typeface.BOLD);
        mTitle.setSingleLine(true);

        TextView mSub = new TextView(ctx);
        String tele = DeviceStatusReader.buildTelemetryLine(ctx, weather);
        mSub.setText(tele.isEmpty() ? "点按右侧控制播放" : tele);
        mSub.setTextColor(TEXT_SUB);
        mSub.setTextSize(9.0f);
        mSub.setSingleLine(true);
        mSub.setEllipsize(TextUtils.TruncateAt.END);
        mText.addView(mTitle);
        mText.addView(mSub);
        media.addView(mText, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        int btnDim = Math.round(30f * dp);
        int gap = Math.round(4f * dp);
        addMediaBtn(media, OrbIconPainter.ICON_MEDIA_PREV, KeyEvent.KEYCODE_MEDIA_PREVIOUS, btnDim, gap);
        addMediaBtn(media, OrbIconPainter.ICON_MEDIA_PLAY, KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE, btnDim, gap);
        addMediaBtn(media, OrbIconPainter.ICON_MEDIA_NEXT, KeyEvent.KEYCODE_MEDIA_NEXT, btnDim, 0);

        card.addView(media);
    }

    private void addMediaBtn(LinearLayout row, String iconId, int keyCode, int dim, int rightGap) {
        CircleIconView btn = new CircleIconView(getContext(), iconId, 0x16FFFFFF, 0x24FFFFFF, 0xFFF1F5F9, 13.5f * dp);
        btn.setOnClickListener(v -> dispatchMediaKey(keyCode));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dim, dim);
        lp.rightMargin = rightGap;
        row.addView(btn, lp);
    }

    private void syncTorchRow() {
        if (torchOrb != null) {
            torchOrb.setColors(
                torchOn ? 0x48F59E0B : 0x14FFFFFF,
                torchOn ? 0x98FBBF24 : 0x24FFFFFF,
                torchOn ? 0xFFFDE68A : 0xFF94A3B8
            );
        }
        if (torchSub != null) torchSub.setText(torchOn ? "已开启" : "已关闭");
    }

    private void toggleTorch() {
        if (cameraManager == null || torchCameraId == null) return;
        try {
            boolean next = !torchOn;
            cameraManager.setTorchMode(torchCameraId, next);
            torchOn = next;
            syncTorchRow();
        } catch (Throwable ignored) {}
    }

    private void toggleAutoRotate() {
        Context ctx = getContext();
        if (!Settings.System.canWrite(ctx)) {
            listener.onRequestWriteSettings();
            return;
        }
        boolean next = !OrbStatusReader.read(ctx).autoRotate;
        if (OrbStatusReader.setAutoRotate(ctx, next)) {
            if (rotateOrb != null) {
                rotateOrb.setColors(
                    next ? 0x4034D399 : 0x14FFFFFF,
                    next ? 0x906EE7B7 : 0x24FFFFFF,
                    next ? 0xFFA7F3D0 : 0xFF94A3B8
                );
            }
            if (rotateSub != null) rotateSub.setText(next ? "已开启" : "已关闭");
        }
    }

    private void applyMediaVolume(int pct) {
        if (audioManager == null) return;
        try {
            int max = Math.max(1, audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC));
            int target = Math.round(pct * max / 100f);
            audioManager.setStreamVolume(AudioManager.STREAM_MUSIC, target, 0);
            volumeMuted = target == 0;
            if (pct > 0) lastNonZeroVolPct = pct;
            if (volumeSlider != null) {
                volumeSlider.setVisualState(pct, volumeMuted,
                    volumeMuted ? OrbIconPainter.ICON_VOLUME_MUTE : OrbIconPainter.ICON_VOLUME);
            }
        } catch (Throwable ignored) {}
    }

    private void toggleMediaMute() {
        if (audioManager == null) return;
        if (volumeMuted) {
            applyMediaVolume(Math.max(20, lastNonZeroVolPct));
        } else {
            applyMediaVolume(0);
        }
    }

    private void dispatchMediaKey(int keyCode) {
        if (audioManager == null) return;
        try {
            long now = SystemClock.uptimeMillis();
            audioManager.dispatchMediaKeyEvent(new KeyEvent(now, now, KeyEvent.ACTION_DOWN, keyCode, 0));
            audioManager.dispatchMediaKeyEvent(new KeyEvent(now, now, KeyEvent.ACTION_UP, keyCode, 0));
        } catch (Throwable ignored) {}
    }

    private String findFlashCameraId() {
        if (cameraManager == null) return null;
        try {
            for (String id : cameraManager.getCameraIdList()) {
                CameraCharacteristics cc = cameraManager.getCameraCharacteristics(id);
                Boolean hasFlash = cc.get(CameraCharacteristics.FLASH_INFO_AVAILABLE);
                Integer facing = cc.get(CameraCharacteristics.LENS_FACING);
                if (Boolean.TRUE.equals(hasFlash) && facing != null && facing == CameraCharacteristics.LENS_FACING_BACK) {
                    return id;
                }
            }
        } catch (Throwable ignored) {}
        return null;
    }

    private void registerTorchCallback() {
        if (cameraManager == null || torchCameraId == null) return;
        try {
            cameraManager.registerTorchCallback(torchCallback, handler);
            torchCallbackRegistered = true;
        } catch (Throwable ignored) {}
    }

    private GradientDrawable rounded(int fill, int stroke, float radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(radius);
        d.setStroke(Math.max(1, Math.round(dp)), stroke);
        return d;
    }
}
