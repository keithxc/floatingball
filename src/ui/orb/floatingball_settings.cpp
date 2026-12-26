#include "floatingball.h"
#include "applauncher.h"
#include "clipboardbubble.h"
#include "quickdeck.h"
#include "systempopover.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include "capturesettings.h"
#include "floatingball_profile.h"
#include "release_update_ui.h"
#include "floatingwindow.h"
#include "motionpreferences.h"
#include <QComboBox>
#include "orbfacestudio.h"
#include "panelbackdrop.h"
#include "panelkeyboard.h"
#include <QCheckBox>
#include <QDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

namespace {

// Flow layouts prefer one long row. Keep that preference from making the
// scroll content wider than its viewport; height-for-width handles reflow.
class SettingsContent final : public QWidget
{
public:
    explicit SettingsContent(QScrollArea *scroll) : QWidget(scroll), m_scroll(scroll) {}
    QSize sizeHint() const override
    {
        QSize hint = QWidget::sizeHint();
        hint.setWidth(qMin(hint.width(), m_scroll->viewport()->width()));
        return hint;
    }
    QSize minimumSizeHint() const override
    {
        QSize hint = QWidget::minimumSizeHint();
        hint.setWidth(0);
        return hint;
    }
private:
    QScrollArea *m_scroll;
};

QString screenStorageKey(QScreen *screen)
{
    if (!screen) return QStringLiteral("default");
    QString raw = screen->name().trimmed();
    if (raw.isEmpty()) raw = screen->model().trimmed();
    if (raw.isEmpty()) return QStringLiteral("default");
    QString out;
    out.reserve(raw.size());
    for (QChar ch : raw) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('_'))
            out.append(ch);
        else
            out.append(QLatin1Char('_'));
    }
    return out.isEmpty() ? QStringLiteral("default") : out;
}

} // namespace

void FloatingBall::loadPreferences()
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    const int layoutVersion = s.value("ball/ringLayoutVersion", 1).toInt();

    m_orbitActions = s.value("ball/quickFanActions", defaultOrbitActions()).toStringList();
    if (layoutVersion < 4) {
        // v4 migration: Ring 0 holds 5 fixed system hubs; outer rings auto-expand all open windows;
        // primary circular 24H clock ball stays visible by default (autoHide = false).
        m_orbitActions = defaultOrbitActions();
        s.setValue("ball/quickFanActions", m_orbitActions);
        s.setValue("ball/statusOrbMode", true);
        if (!s.contains("ball/autoHideV4Migrated")) {
            s.setValue("ball/autoHide", false);
            s.setValue("ball/autoHideV4Migrated", true);
        }
        if (s.value("ball/idleOpacity", 0.38).toReal() < 0.65) {
            s.setValue("ball/idleOpacity", 0.82);
        }
        s.setValue("ball/ringLayoutVersion", 4);
    }
    if (m_orbitActions.size() != kOrbitSlotCount ||
        QSet<QString>(m_orbitActions.begin(), m_orbitActions.end()).size() != kOrbitSlotCount) {
        m_orbitActions = defaultOrbitActions();
    }
    for (const QString &id : m_orbitActions) {
        if (!availableActions().contains(id)) {
            m_orbitActions = defaultOrbitActions();
            break;
        }
    }

    int savedRings = s.value("ball/ringCount", kDefaultRingCount).toInt();
    m_ringCount = qBound(kMinRingCount, savedRings, kMaxRingCount);
    m_dockModeEnabled = s.value("ball/dockModeEnabled", true).toBool();
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    const bool defaultStatusOrb = true;
#else
    const bool defaultStatusOrb = false;
#endif
    m_statusOrbMode = s.value("ball/statusOrbMode", defaultStatusOrb).toBool();
    m_orbFaceConfig = StatusOrbRenderer::loadFaceConfig(s);
    m_multiScreenEnabled = s.value("ball/multiScreenEnabled", true).toBool();
    m_preferredDiameter = qBound(qreal(kMinDiameter), s.value("ball/diameter", m_statusOrbMode ? 60.0 : 56.0).toReal(), qreal(kMaxDiameter));
    m_idleOpacity = qBound(0.15, s.value("ball/idleOpacity", 0.82).toReal(), 1.0);
    m_activeOpacity = qBound(m_idleOpacity, s.value("ball/activeOpacity", 0.94).toReal(), 1.0);
    m_snapEnabled = s.value("ball/snapToEdge", true).toBool();
    m_autoHideEnabled = s.value("ball/autoHide", false).toBool();
    m_autoTuckFullscreen = s.value("ball/autoTuckFullscreen", true).toBool();
    m_crosshairPullEnabled = s.value("ball/crosshairPull", true).toBool();
    m_dockSide = s.value("ball/dockSide", DockRight).toInt();
    if (m_dockSide != DockFree && m_dockSide != DockLeft && m_dockSide != DockRight &&
        m_dockSide != DockTop && m_dockSide != DockBottom)
        m_dockSide = DockRight;
    m_verticalFraction = qBound(0.0, s.value("ball/verticalFraction", 0.58).toReal(), 1.0);
    m_ballOpacity = m_idleOpacity;
}

void FloatingBall::savePreferences()
{
    if (m_profileSession || m_settingsOpen || (m_primaryPeer && (m_primaryPeer->m_profileSession || m_primaryPeer->m_settingsOpen))) return;
    if (m_primaryPeer) {
        saveScreenPlacement();
        return;
    }
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue("ball/quickFanActions", m_orbitActions);
    s.setValue("ball/ringCount", m_ringCount);
    s.setValue("ball/ringLayoutVersion", 4);
    s.setValue("ball/dockModeEnabled", m_dockModeEnabled);
    s.setValue("ball/statusOrbMode", m_statusOrbMode);
    StatusOrbRenderer::saveFaceConfig(s, m_orbFaceConfig);
    s.setValue("ball/multiScreenEnabled", m_multiScreenEnabled);
    s.setValue("ball/diameter", m_preferredDiameter);
    s.setValue("ball/idleOpacity", m_idleOpacity);
    s.setValue("ball/activeOpacity", m_activeOpacity);
    s.setValue("ball/snapToEdge", m_snapEnabled);
    s.setValue("ball/autoHide", m_autoHideEnabled);
    s.setValue("ball/autoTuckFullscreen", m_autoTuckFullscreen);
    s.setValue("ball/crosshairPull", m_crosshairPullEnabled);
    s.setValue("ball/dockSide", m_dockSide);
    s.setValue("ball/verticalFraction", m_verticalFraction);
    saveScreenPlacement();
}

void FloatingBall::loadScreenPlacement()
{
    QScreen *scr = m_assignedScreen ? m_assignedScreen.data() : QGuiApplication::primaryScreen();
    const QString key = screenStorageKey(scr);
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    const QString prefix = QStringLiteral("screens/") + key + QLatin1Char('/');
    if (s.contains(prefix + QStringLiteral("dockSide"))) {
        int side = s.value(prefix + QStringLiteral("dockSide"), m_dockSide).toInt();
        if (side == DockFree || side == DockLeft || side == DockRight || side == DockTop || side == DockBottom)
            m_dockSide = side;
    }
    if (s.contains(prefix + QStringLiteral("verticalFraction"))) {
        m_verticalFraction = qBound(0.0, s.value(prefix + QStringLiteral("verticalFraction"), m_verticalFraction).toReal(), 1.0);
    }
    if (s.contains(prefix + QStringLiteral("diameter"))) {
        m_preferredDiameter = qBound(qreal(kMinDiameter), s.value(prefix + QStringLiteral("diameter"), m_preferredDiameter).toReal(), qreal(kMaxDiameter));
    }
    m_hiddenOnThisScreen = s.value(prefix + QStringLiteral("hidden"), false).toBool();
}

void FloatingBall::saveScreenPlacement() const
{
    if (m_profileSession || m_settingsOpen || (m_primaryPeer && (m_primaryPeer->m_profileSession || m_primaryPeer->m_settingsOpen))) return;
    QScreen *scr = m_assignedScreen ? m_assignedScreen.data() : m_currentScreen.data();
    if (!scr) scr = QGuiApplication::primaryScreen();
    const QString key = screenStorageKey(scr);
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    const QString prefix = QStringLiteral("screens/") + key + QLatin1Char('/');
    s.setValue(prefix + QStringLiteral("dockSide"), m_dockSide);
    s.setValue(prefix + QStringLiteral("verticalFraction"), m_verticalFraction);
    s.setValue(prefix + QStringLiteral("diameter"), m_preferredDiameter);
    s.setValue(prefix + QStringLiteral("hidden"), m_hiddenOnThisScreen);
}

void FloatingBall::syncSharedPreferencesFrom(const FloatingBall *source)
{
    if (!source || source == this) return;
    if (source->m_profileSession) source->m_profileSession->adoptReplica(this);
    m_orbitActions = source->m_orbitActions;
    m_ringCount = source->m_ringCount;
    m_dockModeEnabled = source->m_dockModeEnabled;
    m_statusOrbMode = source->m_statusOrbMode;
    m_orbFaceConfig = source->m_orbFaceConfig;
    m_multiScreenEnabled = source->m_multiScreenEnabled;
    m_idleOpacity = source->m_idleOpacity;
    m_activeOpacity = source->m_activeOpacity;
    m_snapEnabled = source->m_snapEnabled;
    m_autoHideEnabled = source->m_autoHideEnabled;
    m_autoTuckFullscreen = source->m_autoTuckFullscreen;
    m_crosshairPullEnabled = source->m_crosshairPullEnabled;
    m_systemMuted = source->m_systemMuted;
    m_systemVolume = source->m_systemVolume;
    if (!m_autoHideEnabled && !m_manualTucked && !m_fullscreenTucked) expandFromEdge();
    if (!m_snapEnabled) m_dockSide = DockFree;
    else if (m_dockSide == DockFree) m_dockSide = DockRight;
    refreshAttentionBearings();
    update();
    refreshBallOpacity();
    if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
    if (source->m_profileSession) {
        // refreshBallOpacity() may have restarted the idle countdown while this
        // replica was being attached to the previewing primary.
        if (m_idleTimer) m_idleTimer->stop();
        if (m_opacityAnimation) m_opacityAnimation->stop();
        m_ballOpacity = m_idleOpacity;
    }
}

void FloatingBall::broadcastSharedPreferences()
{
    if (m_primaryPeer) {
        m_primaryPeer->broadcastSharedPreferences();
        return;
    }
    for (auto it = m_screenReplicas.begin(); it != m_screenReplicas.end(); ++it) {
        if (it.value()) it.value()->syncSharedPreferencesFrom(this);
    }
}

bool FloatingBall::setOrbitActions(const QStringList &actions)
{
    if (m_primaryPeer) return m_primaryPeer->setOrbitActions(actions);
    if (actions.size() != kOrbitSlotCount ||
        QSet<QString>(actions.begin(), actions.end()).size() != kOrbitSlotCount)
        return false;
    for (const QString &id : actions) {
        if (!availableActions().contains(id)) return false;
    }
    const bool wasOpen = m_orbitVisible;
    closeFan(true);
    m_orbitActions = actions;
    savePreferences();
    broadcastSharedPreferences();
    if (wasOpen) openTapFan();
    return true;
}

void FloatingBall::setRingCount(int rings)
{
    if (m_primaryPeer) {
        m_primaryPeer->setRingCount(rings);
        return;
    }
    const int clamped = qBound(kMinRingCount, rings, kMaxRingCount);
    if (m_ringCount == clamped) return;
    m_ringCount = clamped;
    savePreferences();
    broadcastSharedPreferences();
    if (m_orbitVisible && m_fanOverlay) {
        m_fanOverlay->refreshLiveLayout();
    }
}

void FloatingBall::setDockModeEnabled(bool enabled)
{
    if (m_primaryPeer) {
        m_primaryPeer->setDockModeEnabled(enabled);
        return;
    }
    if (m_dockModeEnabled == enabled) return;
    m_dockModeEnabled = enabled;
    savePreferences();
    broadcastSharedPreferences();
    if (m_orbitVisible && m_fanOverlay) {
        m_fanOverlay->refreshLiveLayout();
    }
}

void FloatingBall::setStatusOrbMode(bool enabled)
{
    if (m_primaryPeer) {
        m_primaryPeer->setStatusOrbMode(enabled);
        return;
    }
    if (m_statusOrbMode == enabled) return;
    m_statusOrbMode = enabled;
    if (m_statusOrbMode && !m_manualTucked && !m_fullscreenTucked) expandFromEdge();
    statusMonitor()->setEnabled(m_statusOrbMode);
    refreshAttentionBearings();
    savePreferences();
    broadcastSharedPreferences();
    update();
    if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
}

void FloatingBall::setOrbFaceConfig(const StatusOrbRenderer::FaceConfig &cfg)
{
    if (m_primaryPeer) {
        m_primaryPeer->setOrbFaceConfig(cfg);
        return;
    }
    if (m_orbFaceConfig == cfg) return;
    m_orbFaceConfig = cfg;
    if (m_statusOrbMode) {
        const QString tipStr = StatusOrbRenderer::buildTooltip(statusMonitor()->snapshot(), m_orbFaceConfig);
        if (!tipStr.isEmpty()) {
            setToolTip(tipStr);
            for (FloatingBall *rep : replicaBalls()) rep->setToolTip(tipStr);
        }
    }
    savePreferences();
    broadcastSharedPreferences();
    update();
}

void FloatingBall::setAutoHideEnabled(bool enabled)
{
    if (m_primaryPeer) {
        m_primaryPeer->setAutoHideEnabled(enabled);
        return;
    }
    if (m_autoHideEnabled == enabled) return;
    m_autoHideEnabled = enabled;
    if (!m_autoHideEnabled && !m_manualTucked && !m_fullscreenTucked) {
        expandFromEdge();
    }
    savePreferences();
    broadcastSharedPreferences();
    refreshBallOpacity();
}

void FloatingBall::setAutoTuckFullscreen(bool enabled)
{
    if (m_primaryPeer) {
        m_primaryPeer->setAutoTuckFullscreen(enabled);
        return;
    }
    if (m_autoTuckFullscreen == enabled) return;
    m_autoTuckFullscreen = enabled;
    m_fullscreenTucked = (m_autoTuckFullscreen && dockModel()->activeWindowFullscreen());
    if (m_fullscreenTucked) tuckToEdgeCapsule(false, true);
    else if (!m_manualTucked && !m_autoHideEnabled) expandFromEdge();
    savePreferences();
    broadcastSharedPreferences();
}

void FloatingBall::showSettings()
{
    const QPointer<QScreen> targetScreen(placementScreen());
    if (m_primaryPeer) {
        m_primaryPeer->openSettingsOnScreen(targetScreen.data(), this);
        return;
    }
    openSettingsOnScreen(targetScreen.data(), this);
}

void FloatingBall::showUpdateSettings()
{
    FloatingBall *owner = m_primaryPeer ? m_primaryPeer.data() : this;
    if (owner->m_settingsDialog) {
        auto *card = owner->m_settingsDialog->findChild<ReleaseUpdateUi::UpdateCard *>(QStringLiteral("updateCard"));
        if (card) card->focusHeading();
        owner->m_settingsDialog->raise();
        owner->m_settingsDialog->activateWindow();
        return;
    }
    owner->m_scrollToUpdates = true;
    showSettings();
}

void FloatingBall::openSettingsOnScreen(QScreen *screen, FloatingBall *invokingBall)
{
    if (m_settingsOpen) return;
    closeFan(true);
    if (m_appLauncher && m_appLauncher->isVisible()) m_appLauncher->hide();
    if (m_systemPopover && m_systemPopover->isVisible()) m_systemPopover->hide();
    if (m_quickDeck && m_quickDeck->isVisible()) m_quickDeck->hide();
    if (m_clipboardBubble && m_clipboardBubble->isVisible()) m_clipboardBubble->hide();
    const QScopedValueRollback<bool> guard(m_settingsOpen, true);

    QPointer<QScreen> targetScreen(screen);
    const QPointer<FloatingBall> invokingOrb(invokingBall);
    auto selectScreen = [&] {
        const auto screens = QGuiApplication::screens();
        auto usable = [&screens](QScreen *candidate) {
            return screens.contains(candidate) && FloatingWindow::isValidScreen(candidate);
        };
        if (usable(targetScreen.data())) return;
        targetScreen = invokingOrb ? invokingOrb->placementScreen() : nullptr;
        if (usable(targetScreen.data())) return;
        targetScreen = invokingOrb ? invokingOrb->assignedScreen() : nullptr;
        if (usable(targetScreen.data())) return;
        targetScreen = QGuiApplication::primaryScreen();
        if (usable(targetScreen.data())) return;
        targetScreen = nullptr;
        for (QScreen *candidate : screens) {
            if (usable(candidate)) {
                targetScreen = candidate;
                break;
            }
        }
    };
    selectScreen();
    if (!targetScreen) return;

    // A replica can be deleted when its screen is unplugged while exec() is
    // running. Keep the stack dialog on the primary orb's QObject lifetime.
    QDialog dialog(this);
    m_settingsDialog = &dialog;
    dialog.setObjectName(QStringLiteral("floatingballSettings"));
    dialog.setWindowTitle(UiLanguage::text("FloatingBall · 悬浮球设置"));
    dialog.setScreen(targetScreen.data());
    PanelBackdrop::configureFloatingSurface(&dialog, true);

    auto *outerLayout = new QVBoxLayout(&dialog);
    // Keep layout minimum hints from exceeding a genuinely small work area.
    outerLayout->setSizeConstraint(QLayout::SetNoConstraint);
    outerLayout->addWidget(new ReleaseUpdateUi::CriticalBanner(&dialog));
    auto *scroll = new QScrollArea(&dialog);
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new SettingsContent(scroll);
    auto *layout = new QVBoxLayout(content);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    scroll->setWidget(content);
    outerLayout->addWidget(scroll);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);

    // Unified single-page studio: 3-view live preview + face slots + compact appearance/behavior
    auto *orbStudio = new OrbFaceStudio(
        statusMonitor(), m_orbFaceConfig, qRound(m_preferredDiameter), m_statusOrbMode, &dialog);
    layout->addWidget(orbStudio);

    auto *divider = new QFrame(&dialog);
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Sunken);
    layout->addWidget(divider);

    auto *formBox = new QVBoxLayout();
    formBox->setContentsMargins(6, 0, 6, 0);
    formBox->setSpacing(8);

    auto *metricsRow = new AdaptiveUi::AdaptiveFlowLayout();
    metricsRow->setSpacing(10);

    auto *diameter = new QSpinBox(&dialog);
    diameter->setObjectName(QStringLiteral("ballDiameter"));
    diameter->setRange(kMinDiameter, kMaxDiameter);
    diameter->setValue(qRound(m_preferredDiameter));
    diameter->setSuffix(QStringLiteral(" px"));
    auto *opacity = new QSpinBox(&dialog);
    opacity->setObjectName(QStringLiteral("ballOpacity"));
    opacity->setRange(15, 100);
    opacity->setValue(qRound(m_idleOpacity * 100));
    opacity->setSuffix(QStringLiteral(" %"));
    auto addMetric = [&](const QString &caption, QSpinBox *field) {
        auto *group = new QWidget(content);
        auto *row = new QVBoxLayout(group);
        row->setContentsMargins(0, 0, 0, 0);
        auto *label = new QLabel(caption, group);
        AdaptiveUi::configureWrapLabel(label);
        label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        label->setBuddy(field);
        field->setMinimumHeight(AdaptiveUi::minControlHeight(field->font()));
        row->addWidget(label);
        row->addWidget(field);
        metricsRow->addWidget(group);
    };
    addMetric(UiLanguage::text("悬浮球尺寸"), diameter);
    addMetric(UiLanguage::text("不透明度"), opacity);
    formBox->addLayout(metricsRow);

    auto *behaviorRow = new AdaptiveUi::AdaptiveFlowLayout();
    behaviorRow->setSpacing(16);

    auto *snap = new OrbSettingsCheckBox(UiLanguage::text("松手贴边吸附"), &dialog);
    snap->setObjectName(QStringLiteral("snapEdgeCheck"));
    snap->setChecked(m_snapEnabled);

    auto *autoTuckFs = new OrbSettingsCheckBox(UiLanguage::text("全屏自动收成胶囊"), &dialog);
    autoTuckFs->setObjectName(QStringLiteral("autoTuckFsCheck"));
    autoTuckFs->setChecked(m_autoTuckFullscreen);

    auto *multiScreen = new OrbSettingsCheckBox(UiLanguage::text("多屏独立显示"), &dialog);
    multiScreen->setObjectName(QStringLiteral("multiScreenCheck"));
    multiScreen->setChecked(m_multiScreenEnabled);

    behaviorRow->addWidget(snap);
    behaviorRow->addWidget(autoTuckFs);
    behaviorRow->addWidget(multiScreen);
    for (auto *check : {snap, autoTuckFs, multiScreen})
        check->setMinimumHeight(AdaptiveUi::minControlHeight(check->font()));
    formBox->addLayout(behaviorRow);
    layout->addLayout(formBox);

    QSettings capturePreferences(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    auto *captureSettings = new CaptureSettings(capturePreferences, content);
    layout->addWidget(captureSettings);

    auto *motionLabel = new QLabel(UiLanguage::text("动画效果"), content);
    AdaptiveUi::configureWrapLabel(motionLabel);
    auto *motion = MotionPreferences::createPicker(content);
    motion->setObjectName(QStringLiteral("settingsMotion"));
    motionLabel->setBuddy(motion);
    layout->addWidget(motionLabel);
    layout->addWidget(motion);
    auto *updateCard = new ReleaseUpdateUi::UpdateCard(content);
    layout->addWidget(updateCard);
    auto *profileError = new QLabel(content);
    profileError->setObjectName(QStringLiteral("settingsProfileError"));
    profileError->setTextFormat(Qt::PlainText);
    profileError->setTextInteractionFlags(Qt::TextSelectableByMouse);
    AdaptiveUi::configureWrapLabel(profileError);
    layout->addWidget(profileError);

    auto *buttons = new QWidget(&dialog);
    auto *buttonFlow = new AdaptiveUi::AdaptiveFlowLayout(buttons);
    auto *save = new QPushButton(UiLanguage::text("保存"), buttons);
    auto *cancel = new QPushButton(UiLanguage::text("取消"), buttons);
    auto *restore = new QPushButton(UiLanguage::text("恢复默认"), buttons);
    auto *importProfile = new QPushButton(UiLanguage::text("导入 JSON 配置"), buttons);
    auto *exportProfile = new QPushButton(UiLanguage::text("导出 JSON 配置"), buttons);
    importProfile->setObjectName(QStringLiteral("settingsImportProfile"));
    exportProfile->setObjectName(QStringLiteral("settingsExportProfile"));
    save->setObjectName(QStringLiteral("settingsSave"));
    cancel->setObjectName(QStringLiteral("settingsCancel"));
    restore->setObjectName(QStringLiteral("settingsRestoreDefaults"));
    save->setDefault(true);
    for (auto *button : {save, cancel, restore, importProfile, exportProfile}) {
        button->setAutoDefault(button == save);
        AdaptiveUi::fitButton(button);
        buttonFlow->addWidget(button);
    }
    outerLayout->addWidget(buttons);

    FloatingBallProfileSession session(this, &dialog,
        {orbStudio, captureSettings, diameter, opacity, snap, autoTuckFs, multiScreen, motion, profileError, updateCard->autoCheckBox()});
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(restore, &QPushButton::clicked, &session, &FloatingBallProfileSession::restoreDefaults);
    connect(importProfile, &QPushButton::clicked, &session, &FloatingBallProfileSession::importFile);
    connect(exportProfile, &QPushButton::clicked, &session, &FloatingBallProfileSession::exportFile);
    connect(save, &QPushButton::clicked, &session, &FloatingBallProfileSession::save);

    PanelKeyboard::install(&dialog, [&dialog] { dialog.reject(); });
    // Revalidate after setup callbacks; an output may have disappeared.
    selectScreen();
    if (!targetScreen) return;
    dialog.setScreen(targetScreen.data());
    if (!targetScreen) return;
    const QRect workArea = targetScreen->availableGeometry();
    dialog.setMinimumWidth(qMin(360, workArea.width()));
    dialog.resize(qMin(600, workArea.width()), qMin(720, workArea.height()));
    // An explicit move marks WA_Moved, bypassing QDialog::adjustPosition(),
    // whose screen switch can destroy/hide the native surface during exec().
    const QPoint centered = workArea.topLeft()
        + QPoint((workArea.width() - dialog.width()) / 2,
                 (workArea.height() - dialog.height()) / 2);
    dialog.move(qBound(workArea.left(), centered.x(),
                       workArea.right() - dialog.width() + 1),
                qBound(workArea.top(), centered.y(),
                       workArea.bottom() - dialog.height() + 1));
    if (m_scrollToUpdates) {
        m_scrollToUpdates = false;
        QTimer::singleShot(0, updateCard, &ReleaseUpdateUi::UpdateCard::focusHeading);
    }
    dialog.exec();
}
