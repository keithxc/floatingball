#include "quickdeck.h"
#include "quickdeckmacros.h"
#include "panelkeyboard.h"
#include "motionpreferences.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include "desktopactions.h"
#include "floatingwindow.h"
#include "uiicons.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
class DeckHeader final : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton) m_offset = e->globalPosition().toPoint() - window()->pos();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton) window()->move(e->globalPosition().toPoint() - m_offset);
    }
private:
    QPoint m_offset;
};
} // namespace

QuickDeck::QuickDeck(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("quickDeck"));
    setProperty("floatingballSurface", true);
    setWindowTitle(UiLanguage::text("FloatingBall · 触控甲板"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint |
                   Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    setProperty("panelBlurInset", 10);
    setProperty("panelBlurRadius", 24);
    resize(372, 360);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);
    auto *card = new QWidget(this);
    card->setObjectName(QStringLiteral("deckCard"));
    auto *contentScroll = new QScrollArea(this);
    contentScroll->setObjectName(QStringLiteral("adaptiveContentScroll"));
    contentScroll->setWidgetResizable(true);
    contentScroll->viewport()->setAutoFillBackground(false);
    contentScroll->setFrameShape(QFrame::NoFrame);
    contentScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    contentScroll->setStyleSheet(QStringLiteral("QScrollArea { background:transparent; border:none; }"));
    contentScroll->setWidget(card);
    outer->addWidget(contentScroll);

    FloatingWindow::setPanelStyleSheet(
        card,
        "QWidget#deckCard { background:transparent; border:none; }"
        "QLabel { color:rgba(226,232,240,175); background:transparent; }"
        "QLabel#deckTitle { color:#f5f8fd; font-weight:700; }"
        "QLabel#sectionTag { color:rgba(203,213,225,165); font-weight:600; }"
        "QToolButton { background:rgba(255,255,255,11); color:#f2f6fc; border:1px solid rgba(255,255,255,22);"
        "              border-radius:14px; padding:6px 4px; font-weight:500; }"
        "QToolButton:hover { background:rgba(255,255,255,22); border:1px solid rgba(255,255,255,36); }"
        "QToolButton:pressed { background:rgba(255,255,255,32); }"
        "QToolButton#dangerTile { background:rgba(244,63,94,24); border:1px solid rgba(251,113,133,65); color:#ffdce2; }"
        "QToolButton#dangerTile:hover { background:rgba(244,63,94,46); }"
        "QToolButton#deckMuteBtn[muted=\"true\"] { background:rgba(244,63,94,38); border:1px solid rgba(251,113,133,95); }"
        "QToolButton#deckClose { background:rgba(255,255,255,10); border:1px solid rgba(255,255,255,20); border-radius:15px; }"
        "QToolButton#deckClose:hover { background:rgba(255,255,255,22); }"
        "QSlider::groove:horizontal { height:8px; background:rgba(255,255,255,16); border-radius:4px; }"
        "QSlider::sub-page:horizontal { background:rgba(124,200,255,195); border-radius:4px; }"
        "QSlider[muted=\"true\"]::sub-page:horizontal { background:rgba(148,163,184,95); border-radius:4px; }"
        "QSlider::handle:horizontal { width:20px; height:20px; margin:-6px 0; background:#f2f6fc; border-radius:10px; }"
        "QSlider[muted=\"true\"]::handle:horizontal { background:#94a3b8; }");

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(10);

    // Header
    auto *header = new DeckHeader(card);
    header->setCursor(Qt::OpenHandCursor);
    auto *hRow = new QHBoxLayout(header);
    hRow->setContentsMargins(0, 0, 0, 0);
    auto *title = new QLabel(UiLanguage::text("触控快捷甲板"), header);
    title->setObjectName(QStringLiteral("deckTitle"));
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
    AdaptiveUi::configureWrapLabel(title);
    auto *heading = new QVBoxLayout();
    heading->addWidget(title);
    auto *sub = new QLabel(UiLanguage::text("点按直接作用于当前窗口"), header);
    sub->setAttribute(Qt::WA_TransparentForMouseEvents);
    AdaptiveUi::configureWrapLabel(sub);
    heading->addWidget(sub);
    hRow->addLayout(heading, 1);
    auto *closeBtn = new QToolButton(header);
    closeBtn->setObjectName(QStringLiteral("deckClose"));
    closeBtn->setAccessibleName(UiLanguage::text("关闭触控甲板"));
    closeBtn->setIcon(FloatingIcons::make(FloatingIcons::Close, QColor("#dce3ed"), 18));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    AdaptiveUi::fitButton(closeBtn);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    auto *keyboardBtn = new QToolButton(header);
    keyboardBtn->setObjectName(QStringLiteral("deckKeyboard"));
    keyboardBtn->setAccessibleName(UiLanguage::text("键盘操作"));
    keyboardBtn->setToolTip(keyboardBtn->accessibleName());
    keyboardBtn->setIcon(FloatingIcons::make(FloatingIcons::Keyboard, QColor("#dce3ed"), 18));
    keyboardBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    AdaptiveUi::fitButton(keyboardBtn);
    connect(keyboardBtn, &QToolButton::clicked, this, [this] { PanelKeyboard::begin(this); });
    hRow->addWidget(keyboardBtn);
    hRow->addWidget(closeBtn);
    layout->addWidget(header);

    auto makeTile = [card](const QString &label, FloatingIcons::Icon icon, const char *name, bool danger = false) {
        auto *b = new QToolButton(card);
        b->setObjectName(QLatin1String(danger ? "dangerTile" : name));
        b->setProperty("tileId", QLatin1String(name));
        b->setText(label);
        b->setAccessibleName(label);
        b->setIcon(FloatingIcons::make(icon, danger ? QColor("#ffb8c4") : QColor("#eef4fc"), 20));
        b->setIconSize(QSize(20, 20));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        AdaptiveUi::fitButton(b);
        b->setMinimumHeight(qMax(58, b->sizeHint().height()));
        b->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    auto runAndFeedback = [this](std::function<DesktopActions::Outcome()> fn, bool autoClose = false) {
        const QPoint center = geometry().center();
        // Dispatch without a stale foreground-action timer. Non-activating deck
        // actions must be resolved by the backend at this click, before hiding.
        QPointer<QuickDeck> guard(this);
        const auto res = fn();
        if (guard && autoClose) guard->hide();
        DesktopActions::showToast(res.message, center);
    };

    // Row 1: Window Touch Rescue (replaces 12pt traffic lights!)
    auto *winTag = new QLabel(UiLanguage::text("当前窗口与标签控制"), card);
    winTag->setObjectName(QStringLiteral("sectionTag"));
    AdaptiveUi::configureWrapLabel(winTag);
    layout->addWidget(winTag);

    auto *grid = new AdaptiveUi::AdaptiveFlowLayout();
    grid->setSpacing(8);
    m_closeWindow = makeTile(UiLanguage::text("关闭标签/窗"), FloatingIcons::Close, "deckCloseWindow", true);
    auto *minWin = makeTile(UiLanguage::text("最小化"), FloatingIcons::Minimize, "deckMinimizeWindow");
    auto *fullWin = makeTile(UiLanguage::text("全屏/最大化"), FloatingIcons::Maximize, "deckFullscreenWindow");
    auto *nextTab = makeTile(UiLanguage::text("切标签页"), FloatingIcons::TabNext, "deckNextTab");

    auto *backBtn = makeTile(UiLanguage::text("返回"), FloatingIcons::Back, "deckBack");
    auto *fwdBtn = makeTile(UiLanguage::text("前进"), FloatingIcons::Forward, "deckForward");
    auto *copyBtn = makeTile(UiLanguage::text("复制"), FloatingIcons::Copy, "deckCopy");
    m_paste = makeTile(UiLanguage::text("粘贴"), FloatingIcons::Paste, "deckPaste");

    // These backends require the original application to remain foreground.
    // Keyboard mode must never send their shortcuts to FloatingBall itself.
    for (QToolButton *b : {m_closeWindow, minWin, fullWin, nextTab, backBtn, fwdBtn, copyBtn, m_paste})
        b->setProperty("panelRequiresForeground", true);
    grid->addWidget(m_closeWindow);
    grid->addWidget(minWin);
    grid->addWidget(fullWin);
    grid->addWidget(nextTab);
    grid->addWidget(backBtn);
    grid->addWidget(fwdBtn);
    grid->addWidget(copyBtn);
    grid->addWidget(m_paste);
    layout->addLayout(grid);

    connect(m_closeWindow, &QToolButton::clicked, this, [this, runAndFeedback] {
        runAndFeedback([target = m_target] { return ForegroundAction::close(target); }, true);
    });
    connect(m_paste, &QToolButton::clicked, this, [this, runAndFeedback] {
        runAndFeedback([target = m_target] { return ForegroundAction::paste(target); }, true);
    });
    connect(minWin, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::minimizeActiveWindow, true); });
    connect(fullWin, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::toggleFullscreenActiveWindow, true); });
    connect(nextTab, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::nextTab, false); });
    connect(backBtn, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::navigateBack, false); });
    connect(fwdBtn, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::navigateForward, false); });
    connect(copyBtn, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::copySelection, false); });

    // Row 3: System Volume Touch Slider
    auto *volRow = new QHBoxLayout();
    volRow->setSpacing(8);
    m_muteBtn = new QToolButton(card);
    m_muteBtn->setObjectName(QStringLiteral("deckMuteBtn"));
    m_muteBtn->setAccessibleName(UiLanguage::text("静音切换"));
    m_muteBtn->setIcon(FloatingIcons::make(FloatingIcons::Volume, QColor("#eef4fc"), 20));
    m_muteBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    AdaptiveUi::fitButton(m_muteBtn);
    m_muteBtn->setMinimumSize(42, qMax(42, AdaptiveUi::minControlHeight(font())));
    m_muteBtn->setCursor(Qt::PointingHandCursor);
    volRow->addWidget(m_muteBtn);

    m_volumeSlider = new QSlider(Qt::Horizontal, card);
    m_volumeSlider->setObjectName(QStringLiteral("deckVolumeSlider"));
    m_volumeSlider->setAccessibleName(UiLanguage::text("音量"));
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(60);
    m_volumeSlider->setMinimumHeight(36);
    // Native slider minimum hints can otherwise force a hidden horizontal range.
    m_volumeSlider->setMinimumWidth(32);
    m_volumeSlider->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    volRow->addWidget(m_volumeSlider, 1);

    m_volumeValue = new QLabel(QStringLiteral("60%"), card);
    m_volumeValue->setMinimumWidth(qMax(m_volumeValue->fontMetrics().horizontalAdvance(QStringLiteral("100%")),
                                       m_volumeValue->fontMetrics().horizontalAdvance(UiLanguage::text("静音"))) + 8);
    m_volumeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    volRow->addWidget(m_volumeValue);
    layout->addLayout(volRow);

    m_volumeDebounce = new QTimer(this);
    m_volumeDebounce->setObjectName(QStringLiteral("deckVolumeWriteTimer"));
    m_volumeDebounce->setSingleShot(true);
    m_volumeDebounce->setInterval(90);
    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int val) {
        ++m_volumeRevision;
        m_pendingVolume = val;
        const bool nowMuted = (val <= 0);
        applyAudioVisuals(val, nowMuted, true);
        m_volumeDebounce->start();
        emit audioStateChanged(val, nowMuted);
    });
    connect(m_volumeDebounce, &QTimer::timeout, this, [this] {
        DesktopActions::setVolume(m_pendingVolume);
    });
    connect(m_muteBtn, &QToolButton::clicked, this, [this] {
        QPointer<QuickDeck> self(this);
        m_volumeDebounce->stop();
        const auto revision = ++m_volumeRevision;
        DesktopActions::toggleMute([self, revision](int vol, bool muted, bool ok) {
            if (!self || !ok || revision != self->m_volumeRevision) return;
            self->applyAudioVisuals(vol, muted, true);
            emit self->audioStateChanged(vol, muted);
        });
    });

    // Row 3b: Screen Brightness Touch Slider (auto-shown when hardware brightness is supported, e.g. Linux laptops)
    m_brightnessRow = new QWidget(card);
    m_brightnessRow->setObjectName(QStringLiteral("deckBrightnessRow"));
    auto *brightLayout = new QHBoxLayout(m_brightnessRow);
    brightLayout->setContentsMargins(0, 0, 0, 0);
    brightLayout->setSpacing(8);
    auto *brightIcon = new QToolButton(m_brightnessRow);
    brightIcon->setEnabled(false);
    brightIcon->setIcon(FloatingIcons::make(FloatingIcons::Sun, QColor("#fde68a"), 19));
    brightIcon->setToolButtonStyle(Qt::ToolButtonIconOnly);
    brightIcon->setAccessibleName(UiLanguage::text("亮度"));
    AdaptiveUi::fitButton(brightIcon);
    brightIcon->setMinimumSize(42, qMax(42, AdaptiveUi::minControlHeight(font())));
    brightLayout->addWidget(brightIcon);

    m_brightnessSlider = new QSlider(Qt::Horizontal, m_brightnessRow);
    m_brightnessSlider->setObjectName(QStringLiteral("deckBrightnessSlider"));
    m_brightnessSlider->setAccessibleName(UiLanguage::text("亮度"));
    m_brightnessSlider->setRange(1, 100);
    m_brightnessSlider->setValue(70);
    m_brightnessSlider->setMinimumHeight(36);
    m_brightnessSlider->setMinimumWidth(32);
    m_brightnessSlider->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    brightLayout->addWidget(m_brightnessSlider, 1);

    m_brightnessValue = new QLabel(QStringLiteral("70%"), m_brightnessRow);
    m_brightnessValue->setMinimumWidth(m_brightnessValue->fontMetrics().horizontalAdvance(QStringLiteral("100%")) + 8);
    m_brightnessValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    brightLayout->addWidget(m_brightnessValue);
    m_brightnessRow->hide();
    layout->addWidget(m_brightnessRow);

    m_brightnessDebounce = new QTimer(this);
    m_brightnessDebounce->setSingleShot(true);
    m_brightnessDebounce->setInterval(80);
    connect(m_brightnessSlider, &QSlider::valueChanged, this, [this](int val) {
        ++m_brightnessRevision;
        m_pendingBrightness = val;
        m_brightnessValue->setText(QStringLiteral("%1%").arg(val));
        m_brightnessDebounce->start();
        emit brightnessStateChanged(val);
    });
    connect(m_brightnessDebounce, &QTimer::timeout, this, [this] {
        DesktopActions::setBrightness(m_pendingBrightness);
    });

    // Row 4: Utilities
    auto *utilRow = new AdaptiveUi::AdaptiveOverflowBar(card, UiLanguage::text("更多操作"));
    auto *imeBtn = makeTile(UiLanguage::text("切输入法"), FloatingIcons::Globe, "deckIme");
#ifdef Q_OS_LINUX
    auto *shotsBtn = makeTile(UiLanguage::text("截屏 / 录屏"), FloatingIcons::Crosshair, "deckCapture");
    auto *deskBtn = makeTile(UiLanguage::text("显示桌面"), FloatingIcons::Desktop, "deckDesktop");
    auto *setBtn = makeTile(UiLanguage::text("悬浮球设置"), FloatingIcons::Settings, "deckSettings");
    for (QToolButton *b : {imeBtn, shotsBtn, deskBtn, setBtn}) utilRow->addButton(b);
    layout->addWidget(utilRow);

    connect(imeBtn, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::switchInputMethod, false); });
    connect(shotsBtn, &QToolButton::clicked, this, [this] { hide(); emit captureRequested(); });
    connect(deskBtn, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::showDesktop, true); });
    connect(setBtn, &QToolButton::clicked, this, [this] { hide(); emit settingsRequested(); });
#else
    auto *shotsBtn = makeTile(UiLanguage::text("区域截图"), FloatingIcons::Crosshair, "deckCapture");
    auto *recBtn = makeTile(UiLanguage::text("屏幕录制"), FloatingIcons::Record, "deckRecord");
    auto *setBtn = makeTile(UiLanguage::text("悬浮球设置"), FloatingIcons::Settings, "deckSettings");
    for (QToolButton *b : {imeBtn, shotsBtn, recBtn, setBtn}) utilRow->addButton(b);
    layout->addWidget(utilRow);

    connect(imeBtn, &QToolButton::clicked, this, [runAndFeedback] { runAndFeedback(DesktopActions::switchInputMethod, false); });
    connect(shotsBtn, &QToolButton::clicked, this, [this] { hide(); emit captureRequested(); });
    connect(recBtn, &QToolButton::clicked, this, [this] { hide(); emit recordRequested(); });
    connect(setBtn, &QToolButton::clicked, this, [this] { hide(); emit settingsRequested(); });
#endif

    layout->addWidget(QuickDeckMacros::createWidget(card));
    FloatingWindow::prepare(this, false);
    PanelKeyboard::install(this, [this] { hide(); });
}

void QuickDeck::reveal(const QPoint &anchor, bool toggle, ForegroundAction::Target foreground)
{
    if (isVisible()) {
        if (toggle) hide();
        else raise();
        return;
    }
    m_target = std::move(foreground);
    m_closeWindow->setEnabled(m_target.canClose());
    m_closeWindow->setToolTip(m_target.canClose() ? UiLanguage::text("关闭打开甲板前的目标窗口")
                                                  : UiLanguage::text("无法确认目标窗口"));
    m_paste->setEnabled(m_target.canPaste());
    m_paste->setText(m_target.canPaste() ? UiLanguage::text("粘贴") : UiLanguage::text("请手动粘贴"));
    m_paste->setAccessibleName(m_paste->text());
    m_anchor = anchor;
    syncVolume();
    syncBrightness();

    AdaptiveUi::fitButton(m_paste);
    QScreen *screen = QGuiApplication::screenAt(anchor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    QPoint target = anchor + QPoint(24, -height() / 2);
    if (screen) {
        disconnect(m_screenDestroyed);
        setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
        m_screenDestroyed = connect(screen, &QObject::destroyed, this, [this] {
            setProperty("floatingballAssignedScreen", QVariant());
        });
        fitToScreen(screen);
        const QRect bounds = screen->availableGeometry();
        if (anchor.x() > bounds.center().x())
            target.setX(anchor.x() - width() - 24);
        else
            target.setX(anchor.x() + 28);
        target.setX(qBound(bounds.left() + 6, target.x(), qMax(bounds.left() + 6, bounds.right() - width() - 5)));
        target.setY(qBound(bounds.top() + 6, anchor.y() - height() / 2, qMax(bounds.top() + 6, bounds.bottom() - height() - 5)));
    }
    move(MotionPreferences::reduced() ? target : target + QPoint(0, 10));
    show();
    raise();
    if (MotionPreferences::reduced()) return;
    auto *anim = new QPropertyAnimation(this, "pos", this);
    anim->setDuration(180);
    anim->setStartValue(pos());
    anim->setEndValue(target);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void QuickDeck::applyAudioVisuals(int percent, bool muted, bool supported)
{
    m_volumeSlider->setEnabled(supported);
    m_muteBtn->setEnabled(supported);
    if (!supported) {
        m_volumeValue->setText(QStringLiteral("--"));
        return;
    }
    m_muted = muted;
    m_lastVolume = qBound(0, percent, 100);
    const QSignalBlocker b(m_volumeSlider);
    m_volumeSlider->setValue(m_lastVolume);
    m_volumeSlider->setProperty("muted", muted);
    m_volumeSlider->style()->unpolish(m_volumeSlider);
    m_volumeSlider->style()->polish(m_volumeSlider);

    m_muteBtn->setProperty("muted", muted);
    m_muteBtn->style()->unpolish(m_muteBtn);
    m_muteBtn->style()->polish(m_muteBtn);
    m_muteBtn->setIcon(FloatingIcons::make(
        muted ? FloatingIcons::VolumeMute : FloatingIcons::Volume,
        muted ? QColor("#ffb8c4") : QColor("#eef4fc"), 20));
    m_muteBtn->setToolTip(muted
        ? UiLanguage::text("系统已静音（静音前 %1%），点击取消静音").arg(m_lastVolume)
        : UiLanguage::text("系统音量 %1%，点击静音").arg(m_lastVolume));
    m_volumeValue->setText(muted ? UiLanguage::text("静音") : QStringLiteral("%1%").arg(m_lastVolume));
    m_volumeValue->setStyleSheet(muted ? QStringLiteral("color:#ff9dad; font-weight:600;") : QString());
}

void QuickDeck::syncVolume()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    QPointer<QuickDeck> self(this);
    if (m_volumeDebounce->isActive()) return;
    const auto revision = ++m_volumeRevision;
    DesktopActions::queryVolume([self, revision](int vol, bool muted, bool ok) {
        if (self) self->acceptVolume(revision, vol, muted, ok);
    });
}

void QuickDeck::syncBrightness()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    QPointer<QuickDeck> self(this);
    if (m_brightnessDebounce->isActive()) return;
    const auto revision = ++m_brightnessRevision;
    DesktopActions::queryBrightness([self, revision](int pct, bool ok) {
        if (self) self->acceptBrightness(revision, pct, ok);
    });
}

void QuickDeck::acceptVolume(quint64 revision, int percent, bool muted, bool supported)
{
    if (revision != m_volumeRevision || m_volumeDebounce->isActive()) return;
    applyAudioVisuals(percent, muted, supported);
    if (supported) emit audioStateChanged(percent, muted);
}

void QuickDeck::acceptBrightness(quint64 revision, int percent, bool supported)
{
    if (revision != m_brightnessRevision || m_brightnessDebounce->isActive()) return;
    m_brightnessRow->setVisible(supported);
    if (!supported) return;
    percent = qBound(1, percent, 100);
    {
        const QSignalBlocker blocker(m_brightnessSlider);
        m_brightnessSlider->setValue(percent);
    }
    m_brightnessValue->setText(QStringLiteral("%1%").arg(percent));
    if (isVisible()) {
        QScreen *screen = QGuiApplication::screenAt(m_anchor);
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (screen) {
            fitToScreen(screen);
            // A reveal animation must not later restore the old pre-resize position.
            for (auto *animation : findChildren<QPropertyAnimation *>(QString(), Qt::FindDirectChildrenOnly)) {
                if (animation->propertyName() == "pos") animation->stop();
            }
            const QRect bounds = screen->availableGeometry().adjusted(6, 6, -6, -6);
            move(qBound(bounds.left(), x(), qMax(bounds.left(), bounds.right() - width() + 1)),
                 qBound(bounds.top(), y(), qMax(bounds.top(), bounds.bottom() - height() + 1)));
        }
    }
    emit brightnessStateChanged(percent); // Last operation: receiver may delete us.
}

void QuickDeck::fitToScreen(QScreen *screen)
{
    if (!screen) return;
    const QSize available = screen->availableGeometry().size() - QSize(12, 12);
    const int w = qMin(qMax(372, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 28),
                       qMax(1, available.width()));
    auto *scroll = findChild<QScrollArea *>(QStringLiteral("adaptiveContentScroll"));
    QLayout *content = scroll->widget()->layout();
    content->invalidate();
    const int contentWidth = w - 20 - scroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    const int h = content->hasHeightForWidth() ? content->totalHeightForWidth(qMax(1, contentWidth))
                                              : content->sizeHint().height();
    resize(w, qMin(qMax(360, h + 20), qMax(1, available.height())));
}

void QuickDeck::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    FloatingWindow::paintLiquidGlass(p, rect(), 10.0, 24.0);
}

void QuickDeck::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}
