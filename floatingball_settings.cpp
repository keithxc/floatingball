#include "floatingball.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include "capturesettings.h"
#include "orbfacestudio.h"
#include "panelbackdrop.h"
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
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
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
    m_verticalFraction = qBound(0.02, s.value("ball/verticalFraction", 0.58).toReal(), 0.98);
    m_ballOpacity = m_idleOpacity;
}

void FloatingBall::savePreferences()
{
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
        m_verticalFraction = qBound(0.02, s.value(prefix + QStringLiteral("verticalFraction"), m_verticalFraction).toReal(), 0.98);
    }
    if (s.contains(prefix + QStringLiteral("diameter"))) {
        m_preferredDiameter = qBound(qreal(kMinDiameter), s.value(prefix + QStringLiteral("diameter"), m_preferredDiameter).toReal(), qreal(kMaxDiameter));
    }
    m_hiddenOnThisScreen = s.value(prefix + QStringLiteral("hidden"), false).toBool();
}

void FloatingBall::saveScreenPlacement() const
{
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
    if (m_primaryPeer) {
        m_primaryPeer->showSettings();
        return;
    }
    if (m_settingsOpen) return;
    const QScopedValueRollback<bool> guard(m_settingsOpen, true);
    expandFromEdge();
    closeFan(true);
    m_idleTimer->stop();

    const StatusOrbRenderer::FaceConfig origFace = m_orbFaceConfig;
    const qreal origDiameter = m_preferredDiameter;
    const QRect origGeometry = geometry();
    const qreal origIdleOpacity = m_idleOpacity;
    const qreal origActiveOpacity = m_activeOpacity;
    bool restoredDefaults = false;

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("floatingballSettings"));
    dialog.setWindowTitle(UiLanguage::text("FloatingBall · 悬浮球设置"));
    PanelBackdrop::configureFloatingSurface(&dialog, true);

    auto *outerLayout = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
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
    connect(orbStudio, &OrbFaceStudio::configChanged, &dialog, [this](const StatusOrbRenderer::FaceConfig &previewCfg) {
        m_orbFaceConfig = previewCfg;
        update();
        for (FloatingBall *rep : replicaBalls()) {
            rep->m_orbFaceConfig = previewCfg;
            rep->update();
        }
    });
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
    connect(diameter, qOverload<int>(&QSpinBox::valueChanged), &dialog, [this, orbStudio](int val) {
        orbStudio->setDiameter(val);
        updateBallGeometry(QSizeF(val * m_screenScale, val * m_screenScale), QPointF(), false, false);
    });

    auto *opacity = new QSpinBox(&dialog);
    opacity->setObjectName(QStringLiteral("ballOpacity"));
    opacity->setRange(25, 100);
    opacity->setValue(qRound(m_idleOpacity * 100));
    opacity->setSuffix(QStringLiteral(" %"));
    connect(opacity, qOverload<int>(&QSpinBox::valueChanged), &dialog, [this](int val) {
        const qreal idleVal = val / 100.0;
        m_idleOpacity = idleVal;
        m_activeOpacity = qMin(1.0, idleVal + 0.12);
        animateBallOpacity(idleVal, 80);
    });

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

    auto *buttons = new QWidget(&dialog);
    auto *buttonFlow = new AdaptiveUi::AdaptiveFlowLayout(buttons);
    auto *save = new QPushButton(UiLanguage::text("保存"), buttons);
    auto *cancel = new QPushButton(UiLanguage::text("取消"), buttons);
    auto *restore = new QPushButton(UiLanguage::text("恢复默认"), buttons);
    save->setObjectName(QStringLiteral("settingsSave"));
    cancel->setObjectName(QStringLiteral("settingsCancel"));
    restore->setObjectName(QStringLiteral("settingsRestoreDefaults"));
    save->setDefault(true);
    for (auto *button : {save, cancel, restore}) {
        button->setAutoDefault(button == save);
        AdaptiveUi::fitButton(button);
        buttonFlow->addWidget(button);
    }
    outerLayout->addWidget(buttons);

    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(restore, &QPushButton::clicked, &dialog, [&, orbStudio] {
        restoredDefaults = true;
        diameter->setValue(60);
        opacity->setValue(82);
        snap->setChecked(true);
        autoTuckFs->setChecked(true);
        multiScreen->setChecked(true);
        orbStudio->setStatusOrbEnabled(true);
        orbStudio->resetDefaults();
        captureSettings->resetDefaults();
    });
    connect(save, &QPushButton::clicked, &dialog, [&, this] {
        if (!captureSettings->saveTo(capturePreferences)) return;
        if (restoredDefaults) {
            m_dockModeEnabled = true;
            m_autoHideEnabled = false;
            m_crosshairPullEnabled = true;
            setStatusOrbMode(true);
            setOrbitActions(defaultOrbitActions());
        }
        m_orbFaceConfig = orbStudio->config();
        m_multiScreenEnabled = multiScreen->isChecked();
        m_snapEnabled = snap->isChecked();
        m_autoTuckFullscreen = autoTuckFs->isChecked();
        m_fullscreenTucked = (m_autoTuckFullscreen && dockModel()->activeWindowFullscreen());
        m_idleOpacity = opacity->value() / 100.0;
        m_activeOpacity = qMin(1.0, m_idleOpacity + 0.12);
        updateBallGeometry(QSizeF(diameter->value() * m_screenScale, diameter->value() * m_screenScale),
                           QPointF(), false, false);
        if (!m_snapEnabled) m_dockSide = DockFree;
        else snapToEdge(false);
        if (m_statusOrbMode) {
            const QString tipStr = StatusOrbRenderer::buildTooltip(statusMonitor()->snapshot(), m_orbFaceConfig);
            if (!tipStr.isEmpty()) {
                setToolTip(tipStr);
                for (FloatingBall *rep : replicaBalls()) rep->setToolTip(tipStr);
            }
        }
        savePreferences();
        syncScreenReplicas();
        broadcastSharedPreferences();
        dialog.accept();
    });

    dialog.setMinimumWidth(360);
    dialog.resize(600, 720);
    if (dialog.exec() != QDialog::Accepted) {
        m_orbFaceConfig = origFace;
        m_preferredDiameter = origDiameter;
        m_idleOpacity = origIdleOpacity;
        m_activeOpacity = origActiveOpacity;
        applyGeometry(origGeometry, false);
        m_expandedDockGeometry = geometry();
        animateBallOpacity(m_idleOpacity, 80);
        update();
        broadcastSharedPreferences();
    }
    refreshBallOpacity();
}
