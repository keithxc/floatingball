#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_widgets.h"
#include "systempopover_displays.h"
#include "desktopactions.h"
#include "systemstatus.h"
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

QHBoxLayout *SystemPopover::buildHomeSliders(QWidget *page)
{
    // Side-by-side slender iOS Vertical Brightness & Volume Sliders
    auto *slidersRow = new QHBoxLayout();
    slidersRow->setContentsMargins(0, 0, 0, 0);
    slidersRow->setSpacing(8);

    m_brightnessSlider = new CapsuleSlider(
        FloatingIcons::Sun, QColor(232, 238, 248), QColor("#fde68a"), page);
    m_brightnessSlider->setObjectName(QStringLiteral("homeBrightnessSlider"));
    m_brightnessSlider->setAccessibleName(UiLanguage::text("亮度"));
    m_brightnessSlider->setAccessibleDescription(UiLanguage::text("使用方向键调节，Home 和 End 跳到两端"));
    m_brightnessSlider->setToolTip(UiLanguage::text("上下拖动或滚轮调节显示器亮度"));
    m_brightnessSlider->setRange(0, 100);
    m_brightnessSlider->setValue(70);
    m_brightnessSlider->setBadgeText(QStringLiteral("70%"));
    auto *brightnessHost = new QWidget(page);
    brightnessHost->setMinimumWidth(0);
    auto *brightnessColumn = new QVBoxLayout(brightnessHost);
    brightnessColumn->setContentsMargins(0, 0, 0, 0);
    brightnessColumn->setSpacing(3);
    brightnessColumn->addWidget(m_brightnessSlider, 1);
    auto *displayEntry = new QToolButton(brightnessHost);
    displayEntry->setObjectName(QStringLiteral("homeDisplaysEntry"));
    displayEntry->setIcon(FloatingIcons::make(FloatingIcons::Desktop, QColor("#d5e0ee"), 14));
    displayEntry->setIconSize(QSize(14, 14));
    displayEntry->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    displayEntry->setToolTip(UiLanguage::text("查看所有显示器，分别调节亮度"));
    displayEntry->setFocusPolicy(Qt::StrongFocus);
    displayEntry->setProperty("panelKeyboardControl", true);
    displayEntry->setProperty("panelKeyboardRole", QStringLiteral("button"));
    displayEntry->setCursor(Qt::PointingHandCursor);
    displayEntry->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    displayEntry->setStyleSheet(QStringLiteral(
        "QToolButton#homeDisplaysEntry { color:#cbd5e1; background:transparent;"
        "border:none; border-radius:7px; padding:2px 3px; }"
        "QToolButton#homeDisplaysEntry:hover, QToolButton#homeDisplaysEntry:focus {"
        "color:#fde68a; background:rgba(253,230,138,20); }"));
    displayEntry->hide();
    brightnessColumn->addWidget(displayEntry, 0, Qt::AlignHCenter);
    slidersRow->addWidget(brightnessHost, 1);

    // Fallback stacked Bento quick-tiles when no hardware brightness control exists
    // (e.g. Mac mini / external HDMI monitor) so Volume keeps its sleek slender capsule shape!
    m_desktopQuickCol = new QWidget(page);
    auto *dqv = new QVBoxLayout(m_desktopQuickCol);
    dqv->setContentsMargins(0, 0, 0, 0);
    dqv->setSpacing(8);
    auto makeMiniTile = [&](FloatingIcons::Icon ico, const QColor &ink, const QString &lbl,
                            const QString &tip, std::function<void()> onClick) {
        auto *b = new QToolButton(m_desktopQuickCol);
        b->setObjectName(QStringLiteral("dndCard"));
        b->setIcon(FloatingIcons::make(ico, ink, 18));
        b->setIconSize(QSize(18, 18));
        b->setText(lbl);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setToolTip(tip);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(QStringLiteral(
            "QToolButton#dndCard { background:rgba(255,255,255,10); color:#e2e8f0;"
            "  border:1px solid rgba(255,255,255,22); border-radius:16px;"
            "  font-weight:600; padding:6px 2px; }"
            "QToolButton#dndCard:hover { background:rgba(255,255,255,20); color:#ffffff; }"
            "QToolButton#dndCard:pressed { background:rgba(255,255,255,30); }"));
        connect(b, &QToolButton::clicked, this, [onClick] { onClick(); });
        return b;
    };
    dqv->addWidget(makeMiniTile(FloatingIcons::Overview, QColor("#93c5fd"), UiLanguage::text("调度"),
                                UiLanguage::text("打开调度中心 / 多任务视图"),
                                [this] { hide(); DesktopActions::showOverview(); }), 1);
    dqv->addWidget(makeMiniTile(FloatingIcons::Sun, QColor("#fde68a"), UiLanguage::text("显示器"),
                                UiLanguage::text("打开显示器设置"),
                                [this] { hide(); if (m_monitor) m_monitor->openKdeModule(QStringLiteral("display")); }), 1);
    m_desktopQuickCol->hide();
    slidersRow->addWidget(m_desktopQuickCol, 1);

    m_displayBrightness = new DisplayBrightnessState(this);
    m_displayBrightness->onOpenPage = [this] { showPage(PageDisplay); };
    m_displayBrightness->onTelemetry = [this](int percent, bool available) {
        QPointer<SystemPopover> self(this);
        if (m_monitor) m_monitor->updateBrightness(percent, available);
        if (self && available) emit self->brightnessStateChanged(percent);
    };
    m_displayBrightness->attachHome(m_brightnessSlider, m_desktopQuickCol, displayEntry);

    m_volumeSlider = new CapsuleSlider(
        FloatingIcons::Volume, QColor(124, 200, 255), QColor("#bae6fd"), page);
    m_volumeSlider->setObjectName(QStringLiteral("homeVolumeSlider"));
    m_volumeSlider->setAccessibleName(UiLanguage::text("音量"));
    m_volumeSlider->setAccessibleDescription(UiLanguage::text("使用方向键调节音量，按 Enter 或空格切换静音"));
    m_volumeSlider->setToolTip(UiLanguage::text("上下拖动调节音量 · 轻点底部图标或右键切换静音"));
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(60);
    m_volumeSlider->setBadgeText(QStringLiteral("60%"));
    slidersRow->addWidget(m_volumeSlider, 1);

    m_volumeDebounce = new QTimer(this);
    m_volumeDebounce->setSingleShot(true);
    m_volumeDebounce->setInterval(75);
    m_volumeSlider->onValueChanged = [this](int val) {
        m_lastVolume = val;
        if (m_muted && val > 0) m_muted = false;
        applyAudioVisuals(val, m_muted, true);
        emit audioStateChanged(val, m_muted);
        m_volumeDebounce->start();
    };
    m_volumeSlider->onIconTapped = [this] {
        QPointer<SystemPopover> self(this);
        DesktopActions::toggleMute([self](int vol, bool muted, bool ok) {
            if (!self || !ok) return;
            self->applyAudioVisuals(vol, muted, true);
            emit self->audioStateChanged(vol, muted);
        });
    };
    connect(m_volumeDebounce, &QTimer::timeout, this, [this] {
        DesktopActions::setVolume(m_volumeSlider->value());
    });

    return slidersRow;
}

void SystemPopover::applyAudioVisuals(int percent, bool muted, bool supported)
{
    m_volumeSlider->setEnabled(supported);
    if (!supported) {
        m_volumeSlider->setBadgeText(QStringLiteral("--"));
        m_volumeSlider->setIcon(FloatingIcons::VolumeMute);
        return;
    }
    m_muted = muted;
    m_lastVolume = qBound(0, percent, 100);
    m_volumeSlider->setValue(m_lastVolume);
    m_volumeSlider->setMutedAppearance(muted);
    m_volumeSlider->setIcon(muted ? FloatingIcons::VolumeMute : FloatingIcons::Volume);
    m_volumeSlider->setBadgeText(muted ? UiLanguage::text("静音") : QStringLiteral("%1%").arg(m_lastVolume));
}

void SystemPopover::syncVolume()
{
    // Injected display fixtures also opt into the offscreen in-memory audio backend.
    if (QGuiApplication::platformName() == QLatin1String("offscreen") &&
        !DesktopActions::hasDisplayBrightnessBackendForTesting()) return;
    QPointer<SystemPopover> self(this);
    DesktopActions::queryVolume([self](int vol, bool muted, bool ok) {
        if (!self) return;
        self->applyAudioVisuals(vol, muted, ok);
        if (ok) emit self->audioStateChanged(vol, muted);
    });
}

bool SystemPopover::hasPendingBrightnessWrites() const
{
    return m_displayBrightness && m_displayBrightness->hasPendingBrightnessWrites();
}

void SystemPopover::syncBrightness()
{
    if (m_displayBrightness) m_displayBrightness->refresh();
}
