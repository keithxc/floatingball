#include "floatingball_profile.h"
#include "floatingball.h"
#include "release_update_checker.h"
#include "capturesettings.h"
#include "orbfacestudio.h"
#include "profile.h"
#include "motionpreferences.h"
#include "floatingwindow.h"
#include "screengeometry_p.h"
#include <QWindow>
#include "uilanguage.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
QString storageKey(QScreen *screen)
{
    QString raw = screen ? screen->name().trimmed() : QString();
    if (raw.isEmpty() && screen) raw = screen->model().trimmed();
    if (raw.isEmpty()) return QStringLiteral("default");
    for (QChar &ch : raw)
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('-') && ch != QLatin1Char('_')) ch = QLatin1Char('_');
    return raw;
}
QJsonObject faceJson(const StatusOrbRenderer::FaceConfig &face)
{
    using namespace StatusOrbRenderer;
    return {{"topArc", metricSlotId(face.topArc)}, {"leftArc", metricSlotId(face.leftArc)},
            {"rightArc", metricSlotId(face.rightArc)}, {"bottomDots", metricSlotId(face.bottomDots)},
            {"centerMode", centerModeId(face.centerMode)}, {"accentTheme", accentThemeId(face.accentTheme)},
            {"showPrivacyDots", face.showPrivacyDots}, {"showRadarDots", face.showRadarDots}};
}
StatusOrbRenderer::FaceConfig faceConfig(const QJsonObject &face)
{
    using namespace StatusOrbRenderer;
    FaceConfig cfg;
    cfg.topArc = metricSlotFromId(face.value("topArc").toString());
    cfg.leftArc = metricSlotFromId(face.value("leftArc").toString());
    cfg.rightArc = metricSlotFromId(face.value("rightArc").toString());
    cfg.bottomDots = metricSlotFromId(face.value("bottomDots").toString());
    cfg.centerMode = centerModeFromId(face.value("centerMode").toString());
    cfg.accentTheme = accentThemeFromId(face.value("accentTheme").toString());
    cfg.showPrivacyDots = face.value("showPrivacyDots").toBool(true);
    cfg.showRadarDots = face.value("showRadarDots").toBool(true);
    return cfg;
}
} // namespace

FloatingBallProfileSession::FloatingBallProfileSession(FloatingBall *ball, QDialog *dialog, Editors editors)
    : QObject(dialog), m_ball(ball), m_dialog(dialog), m_editors(editors), m_studio(editors.studio)
{
    setObjectName(QStringLiteral("settingsProfileSession"));
    for (QScreen *screen : QGuiApplication::screens())
        m_outputs.append({screen, screen->geometry(), screen->availableGeometry(),
                          screen->logicalDotsPerInch(), screen->devicePixelRatio()});
    QList<FloatingBall *> balls{ball};
    balls.append(ball->replicaBalls());
    for (FloatingBall *peer : balls) {
        m_original.append({peer, liveBall(peer), peer->m_orbFaceConfig, peer->geometry(),
                           peer->m_expandedDockGeometry, peer->m_screenBounds, peer->m_currentScreen, peer->m_assignedScreen,
                           peer->m_ballOpacity, peer->m_screenScale,
                           peer->m_hiddenOnThisScreen, peer->isVisible(), peer->m_edgeTucked,
                           peer->m_manualTucked, peer->m_fullscreenTucked, peer->m_settingsOpen,
                           peer->m_userHiddenAll, peer->m_hasBeenShown, peer->m_waylandSurfaceClosed,
                           TimerState(peer->m_idleTimer), TimerState(peer->m_outputRecoveryTimer),
                           TimerState(peer->m_outputSettleTimer),
                           peer->toolTip()});
        peer->m_profileSession = this;
        peer->m_settingsOpen = true;
        peer->m_idleTimer->stop();
        if (peer->m_geometryAnimation) peer->m_geometryAnimation->stop();
        if (peer->m_opacityAnimation) peer->m_opacityAnimation->stop();
    }
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    QString error;
    if (!Profile::read(settings, &m_draft, &error)) {
        m_draft = fallbackProfile(settings, liveBall(ball), faceJson(StatusOrbRenderer::loadFaceConfig(settings)));
        m_draft.insert("updates", QJsonObject{{"autoCheckUpdates", settings.value("updates/autoCheckUpdates", true).toBool()}});
        fail(UiLanguage::text("配置文件无效：%1").arg(error));
    }
    // CaptureSettings already loaded raw local commands, including invalid ones.
    loadEditors(false);
    if (editors.autoCheckUpdates) {
        connect(editors.autoCheckUpdates, &QCheckBox::toggled, this, [this](bool value) {
            if (!m_loading && !m_finished) m_draft.insert("updates", QJsonObject{{"autoCheckUpdates", value}});
        });
    }
    connect(editors.diameter, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_loading || m_finished || !m_ball) return;
        editDiameter(value);
        m_editors.studio->setDiameter(value);
        preview();
    });
    connect(editors.opacity, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        if (m_loading || m_finished) return;
        editBall("idleOpacity", value / 100.0);
        editBall("activeOpacity", qMin(1.0, value / 100.0 + 0.12));
        preview();
    });
    for (const auto &entry : {qMakePair(editors.snap, "snapToEdge"),
                              qMakePair(editors.fullscreen, "autoTuckFullscreen"),
                              qMakePair(editors.multiScreen, "multiScreenEnabled")}) {
        connect(entry.first, &QCheckBox::toggled, this, [this, key = entry.second](bool value) {
            if (m_loading || m_finished) return;
            editBall(key, value);
            preview();
        });
    }
    connect(editors.studio, &OrbFaceStudio::configChanged, this, [this](const StatusOrbRenderer::FaceConfig &cfg) {
        if (m_loading || m_finished) return;
        m_draft.insert("orbFace", faceJson(cfg));
        preview();
    });
    connect(editors.motion, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (m_loading || m_finished) return;
        m_draft.insert("motion", m_editors.motion->currentData().toString());
        MotionPreferences::setPreview(m_draft.value("motion").toString());
    });
    connect(dialog, &QDialog::finished, this, [this] { finish(); });
    ball->closeFan(true);
    ball->expandFromEdge();
}
FloatingBallProfileSession::~FloatingBallProfileSession()
{
    finish();
}
void FloatingBallProfileSession::adoptReplica(FloatingBall *ball)
{
    if (!ball || !m_ball || m_ball->m_profileSession != this) return;
    bool original = false;
    for (const auto &saved : m_original) if (saved.ball == ball) original = true;
    if (!original && !m_newReplicas.contains(ball)) m_newReplicas.append(ball);
    ball->m_profileSession = this;
    ball->m_settingsOpen = true;
    if (ball->m_idleTimer) ball->m_idleTimer->stop();
}
void FloatingBallProfileSession::finish()
{
    if (m_finished) return;
    m_finished = true;
    if (m_studio) m_studio->stopLivePreview();
    // Clearing motion can finish animations through its changed signal. Restore
    // the runtime snapshot only after those callbacks have completed.
    MotionPreferences::clearPreview();
    FloatingWindow::clearPanelAppearancePreview();
    if (!m_committed) rollback();
    for (const auto &original : m_original) {
        if (!original.ball) continue;
        original.ball->m_settingsOpen = original.settingsOpen;
        original.ball->m_profileSession = nullptr;
    }
    for (const auto &replica : m_newReplicas) {
        if (!replica) continue;
        replica->m_settingsOpen = false;
        replica->m_profileSession = nullptr;
    }
}
QJsonObject FloatingBallProfileSession::liveBall(FloatingBall *ball) const
{
    return {{"quickFanActions", QJsonArray::fromStringList(ball->m_orbitActions)},
            {"ringCount", ball->m_ringCount}, {"dockModeEnabled", ball->m_dockModeEnabled},
            {"statusOrbMode", ball->m_statusOrbMode}, {"multiScreenEnabled", ball->m_multiScreenEnabled},
            {"diameter", ball->m_preferredDiameter}, {"idleOpacity", ball->m_idleOpacity},
            {"activeOpacity", ball->m_activeOpacity}, {"snapToEdge", ball->m_snapEnabled},
            {"autoHide", ball->m_autoHideEnabled}, {"autoTuckFullscreen", ball->m_autoTuckFullscreen},
            {"crosshairPull", ball->m_crosshairPullEnabled}, {"dockSide", ball->m_dockSide},
            {"verticalFraction", ball->m_verticalFraction}};
}
void FloatingBallProfileSession::applyBall(FloatingBall *ball, const QJsonObject &values)
{
    ball->m_orbitActions.clear();
    for (const auto &value : values.value("quickFanActions").toArray()) ball->m_orbitActions.append(value.toString());
    ball->m_ringCount = values.value("ringCount").toInt();
    ball->m_dockModeEnabled = values.value("dockModeEnabled").toBool();
    ball->m_statusOrbMode = values.value("statusOrbMode").toBool();
    ball->m_multiScreenEnabled = values.value("multiScreenEnabled").toBool();
    ball->m_preferredDiameter = values.value("diameter").toDouble();
    ball->m_idleOpacity = values.value("idleOpacity").toDouble();
    ball->m_activeOpacity = values.value("activeOpacity").toDouble();
    ball->m_snapEnabled = values.value("snapToEdge").toBool();
    ball->m_autoHideEnabled = values.value("autoHide").toBool();
    ball->m_autoTuckFullscreen = values.value("autoTuckFullscreen").toBool();
    ball->m_crosshairPullEnabled = values.value("crosshairPull").toBool();
    ball->m_dockSide = values.value("dockSide").toInt();
    ball->m_verticalFraction = values.value("verticalFraction").toDouble();
}
void FloatingBallProfileSession::editBall(const char *key, const QJsonValue &value)
{
    auto ball = m_draft.value("ball").toObject();
    ball.insert(QLatin1String(key), value);
    m_draft.insert("ball", ball);
}
void FloatingBallProfileSession::editDiameter(int value)
{
    QScreen *screen = m_ball->placementScreen();
    if (!screen) return;
    auto screens = m_draft.value("screens").toObject();
    const QString key = storageKey(screen);
    auto placement = screens.value(key).toObject();
    if (placement.isEmpty()) {
        const auto defaults = m_draft.value("ball").toObject();
        placement = {{"dockSide", defaults.value("dockSide")},
                     {"verticalFraction", defaults.value("verticalFraction")}, {"hidden", false}};
    }
    placement.insert("diameter", value);
    screens.insert(key, placement);
    m_draft.insert("screens", screens);
}
void FloatingBallProfileSession::fail(const QString &message)
{
    m_editors.error->setText(message);
}
void FloatingBallProfileSession::loadEditors(bool loadCapture)
{
    const QScopedValueRollback<bool> loading(m_loading, true);
    const auto ball = m_draft.value("ball").toObject();
    // Widget precision is presentational; only explicit edits change the JSON.
    const auto screen = m_draft.value("screens").toObject().value(storageKey(m_ball->placementScreen())).toObject();
    m_editors.diameter->setValue(qRound(screen.value("diameter").toDouble(ball.value("diameter").toDouble())));
    m_editors.opacity->setValue(qRound(ball.value("idleOpacity").toDouble() * 100));
    m_editors.snap->setChecked(ball.value("snapToEdge").toBool());
    m_editors.fullscreen->setChecked(ball.value("autoTuckFullscreen").toBool());
    m_editors.multiScreen->setChecked(ball.value("multiScreenEnabled").toBool());
    if (m_editors.autoCheckUpdates)
        m_editors.autoCheckUpdates->setChecked(m_draft.value("updates").toObject().value("autoCheckUpdates").toBool(true));
    m_editors.studio->setConfig(faceConfig(m_draft.value("orbFace").toObject()));
    m_editors.studio->setStatusOrbEnabled(ball.value("statusOrbMode").toBool());
    m_editors.studio->setDiameter(m_editors.diameter->value());
    if (loadCapture) m_editors.capture->setProfile(m_draft.value("capture").toObject(), m_imported);
    m_editors.motion->setCurrentIndex(m_editors.motion->findData(m_draft.value("motion").toString()));
}

void FloatingBallProfileSession::preview()
{
    if (m_finished || !m_ball) return;
    const auto values = m_draft.value("ball").toObject();
    const auto screens = m_draft.value("screens").toObject();
    QList<QPointer<FloatingBall>> balls{m_ball};
    for (FloatingBall *peer : m_ball->replicaBalls()) balls.append(peer);
    for (const auto &ball : balls) {
        if (!ball) continue;
        adoptReplica(ball);
        // Topology remains stable while reviewing. Applying a multi-screen draft
        // must not delete replicas (and their rollback snapshots) before Save.
        const bool multiScreen = ball->m_multiScreenEnabled;
        applyBall(ball, values);
        ball->m_multiScreenEnabled = multiScreen;
        ball->m_orbFaceConfig = faceConfig(m_draft.value("orbFace").toObject());
        const auto screen = screens.value(storageKey(ball->m_assignedScreen)).toObject();
        if (!screen.isEmpty()) {
            ball->m_dockSide = screen.value("dockSide").toInt();
            ball->m_verticalFraction = screen.value("verticalFraction").toDouble();
            ball->m_preferredDiameter = screen.value("diameter").toDouble();
        }
        // Keep the preview orb visible, even when a profile hides this output.
        // Visibility/topology is reconciled after the atomic commit.
        ball->expandFromEdge();
        ball->adaptToScreen();
        if (ball->m_opacityAnimation) ball->m_opacityAnimation->stop();
        ball->m_ballOpacity = ball->m_idleOpacity;
        ball->update();
        if (ball->m_fanOverlay) ball->m_fanOverlay->refreshLiveLayout();
    }
    MotionPreferences::setPreview(m_draft.value("motion").toString());
    const auto appearance = m_draft.value("appearance").toObject();
    FloatingWindow::previewPanelAppearance(appearance.value("panelTintOpacity").toDouble(),
                                          appearance.value("panelBlurEnabled").toBool());
}

void FloatingBallProfileSession::restorePlacement(FloatingBall *ball)
{
    const auto screens = QGuiApplication::screens();
    const auto live = [&screens](QScreen *s) { return screens.contains(s) && FloatingWindow::isValidScreen(s); };
    QScreen *screen = ball->m_assignedScreen;
    if (!live(screen)) screen = QGuiApplication::primaryScreen();
    if (!live(screen)) {
        screen = nullptr;
        for (QScreen *candidate : screens) if (live(candidate)) { screen = candidate; break; }
    }
    ball->m_currentScreen = ball->m_assignedScreen = screen;
    ball->setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
    ball->m_edgeTucked = false;
    ball->m_expandedDockGeometry = ball->m_screenBounds = {};
    if (!screen) { ball->hide(); ball->m_waylandSurfaceClosed = true; return; }
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    ball->m_preferredDiameter = qBound(qreal(FloatingBall::kMinDiameter),
        settings.value("ball/diameter", ball->m_statusOrbMode ? 60.0 : 56.0).toReal(), qreal(FloatingBall::kMaxDiameter));
    ball->m_dockSide = settings.value("ball/dockSide", FloatingBall::DockRight).toInt();
    if (ball->m_dockSide != FloatingBall::DockFree && ball->m_dockSide != FloatingBall::DockLeft
        && ball->m_dockSide != FloatingBall::DockRight && ball->m_dockSide != FloatingBall::DockTop
        && ball->m_dockSide != FloatingBall::DockBottom)
        ball->m_dockSide = FloatingBall::DockRight;
    ball->m_verticalFraction = qBound(0.0, settings.value("ball/verticalFraction", .58).toDouble(), 1.0);
    ball->loadScreenPlacement();
    if (ball->m_geometryAnimation) ball->m_geometryAnimation->stop();
    if (ball->m_waylandSurfaceClosed || (ball->windowHandle() && ball->windowHandle()->screen() != screen))
        ball->hide();
    ball->m_waylandSurfaceClosed = false;
    if (ball->windowHandle()) ball->windowHandle()->setScreen(screen);
    ball->adaptToScreen();
    if (ball->m_manualTucked || ball->m_fullscreenTucked) ball->tuckToEdgeCapsule(ball->m_manualTucked, false);
}

void FloatingBallProfileSession::rollback()
{
    if (!m_ball) return;
    bool topologyChanged = m_outputs.size() != QGuiApplication::screens().size();
    for (const auto &output : m_outputs) topologyChanged = topologyChanged || !output.unchanged();
    // Restore shared policy before reconciling: sync can destroy removed peers
    // and create new ones. Every retained reference across it must be guarded.
    for (const Runtime &original : m_original) {
        if (!original.ball) continue;
        applyBall(original.ball, original.values);
        original.ball->m_orbFaceConfig = original.face;
        original.ball->m_hiddenOnThisScreen = original.hidden;
        original.ball->m_userHiddenAll = original.userHiddenAll;
        original.ball->m_hasBeenShown = original.hasBeenShown;
    }
    if (topologyChanged) {
        restorePlacement(m_ball);
        m_ball->syncScreenReplicas();
    }
    for (const Runtime &original : m_original) {
        QPointer<FloatingBall> ball = original.ball;
        if (!ball) continue;
        applyBall(ball, original.values);
        ball->m_orbFaceConfig = original.face;
        ball->m_hiddenOnThisScreen = original.hidden;
        ball->m_manualTucked = original.manualTucked;
        ball->m_fullscreenTucked = original.fullscreenTucked;
        ball->m_userHiddenAll = original.userHiddenAll;
        const bool exact = placementUnchanged(original);
        if (exact) {
            ball->m_currentScreen = original.currentScreen;
            ball->m_assignedScreen = original.assignedScreen;
            ball->setProperty("floatingballAssignedScreen", QVariant::fromValue(original.assignedScreen.data()));
        } else {
            restorePlacement(ball);
            if (original.edgeTucked && ball->m_currentScreen) ball->tuckToEdgeCapsule(original.manualTucked, false);
        }
        ball->setVisible(exact ? original.visible : (ball->m_currentScreen && !ball->m_hiddenOnThisScreen
                         && !ball->m_userHiddenAll && hadBeenShown()));
        if (!ball) continue;
        ball->m_hasBeenShown = original.hasBeenShown;
        if (ball->m_geometryAnimation) ball->m_geometryAnimation->stop();
        if (ball->m_opacityAnimation) ball->m_opacityAnimation->stop();
        if (exact) {
            ball->m_edgeTucked = original.edgeTucked;
            ball->m_expandedDockGeometry = original.expandedGeometry;
            ball->m_screenBounds = original.screenBounds;
            ball->m_screenScale = original.screenScale;
            ball->m_waylandSurfaceClosed = original.waylandSurfaceClosed;
            const QScopedValueRollback<bool> guard(ball->m_adaptingScreen, true);
            ball->applyGeometry(original.geometry, false);
        }
        ball->m_ballOpacity = original.ballOpacity;
        ball->setToolTip(original.tooltip);
        ball->update();
    }
    // Work on a copy: showing a ball can attach more replicas synchronously.
    const auto replicas = m_newReplicas;
    for (const auto &replica : replicas) {
        if (!replica) continue;
        applyBall(replica, m_original.first().values);
        replica->m_orbFaceConfig = m_original.first().face;
        replica->m_userHiddenAll = m_original.first().userHiddenAll;
        replica->m_fullscreenTucked = replica->m_autoTuckFullscreen && replica->dockModel()->activeWindowFullscreen();
        restorePlacement(replica);
        replica->setVisible(replica->m_currentScreen && !replica->m_hiddenOnThisScreen
                            && !replica->m_userHiddenAll && hadBeenShown());
        if (!replica) continue;
        replica->setToolTip(StatusOrbRenderer::buildTooltip(replica->statusMonitor()->snapshot(), replica->m_orbFaceConfig));
        replica->refreshBallOpacity();
        replica->update();
    }
    // All show/sync callbacks have finished. Restore configurations as well as
    // activity; a remaining countdown must never become the next interval.
    for (const auto &original : m_original) {
        if (!original.ball) continue;
        original.idle.restore(original.ball->m_idleTimer);
        original.recovery.restore(original.ball->m_outputRecoveryTimer);
        original.settle.restore(original.ball->m_outputSettleTimer);
    }
}

bool FloatingBallProfileSession::importBytes(const QByteArray &bytes)
{
    if (m_finished || !m_ball) return false;
    QJsonObject decoded;
    QString error;
    if (!Profile::decode(bytes, &decoded, &error)) {
        fail(UiLanguage::text("配置文件无效：%1").arg(error));
        return false;
    }
    m_draft = decoded;
    m_imported = true;
    loadEditors();
    preview();
    fail(UiLanguage::text("配置已导入草稿。请检查预览和命令；保存后生效，取消将还原。"));
    return true;
}

bool FloatingBallProfileSession::candidate(QJsonObject *result, bool requireReview, QJsonObject *approvedCapture)
{
    if (m_finished) return false;
    QJsonObject capture;
    QJsonObject approvals;
    if (!m_editors.capture->profile(&capture, requireReview, &approvals)) {
        fail(UiLanguage::text("请检查截图与录屏命令。"));
        return false;
    }
    QJsonObject proposed = m_draft;
    proposed.insert("capture", capture);
    QString error;
    if (m_imported ? !Profile::decode(QJsonDocument(proposed).toJson(QJsonDocument::Compact), result, &error)
                   : !Profile::validateLocalEdit(proposed, &error)) {
        fail(UiLanguage::text("配置文件无效：%1").arg(error));
        return false;
    }
    if (!m_imported) *result = proposed;
    if (approvedCapture) *approvedCapture = approvals;
    return true;
}

QByteArray FloatingBallProfileSession::exportBytes()
{
    QJsonObject result;
    if (!candidate(&result, false)) return {};
    const QJsonDocument document(result);
    QByteArray encoded = document.toJson(QJsonDocument::Indented);
    if (encoded.size() > Profile::maxBytes) encoded = document.toJson(QJsonDocument::Compact);
    if (encoded.size() > Profile::maxBytes) {
        fail(UiLanguage::text("配置文件过大。"));
        return {};
    }
    return encoded;
}

void FloatingBallProfileSession::importFile()
{
    const QString path = QFileDialog::getOpenFileName(m_dialog, UiLanguage::text("导入 JSON 配置"),
                                                    {}, UiLanguage::text("JSON 配置 (*.json)"));
    if (path.isEmpty()) return;
    importPath(path);
}

bool FloatingBallProfileSession::importPath(const QString &path)
{
    if (m_finished || !m_ball) return false;
    const QFileInfo info(path);
    if (!info.isFile()) {
        fail(UiLanguage::text("请选择普通 JSON 配置文件。"));
        return false;
    }
    if (info.size() > Profile::maxBytes) {
        fail(UiLanguage::text("配置文件过大。"));
        return false;
    }
    QFile file(path);
#ifdef Q_OS_UNIX
    // Avoid blocking if the selected regular file is replaced with a FIFO
    // between metadata inspection and opening. Validate the opened handle too.
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    struct stat metadata;
    if (fd < 0) {
        fail(UiLanguage::text("无法读取配置文件。"));
        return false;
    }
    if (::fstat(fd, &metadata) != 0 || !S_ISREG(metadata.st_mode)) {
        ::close(fd);
        fail(UiLanguage::text("请选择普通 JSON 配置文件。"));
        return false;
    }
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
#else
    if (!file.open(QIODevice::ReadOnly)) {
#endif
        fail(UiLanguage::text("无法读取配置文件：%1").arg(file.errorString()));
        return false;
    }
    if (file.size() > Profile::maxBytes) {
        fail(UiLanguage::text("配置文件过大。"));
        return false;
    }
    const QByteArray bytes = file.read(Profile::maxBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        fail(UiLanguage::text("无法读取配置文件：%1").arg(file.errorString()));
        return false;
    }
    if (bytes.size() > Profile::maxBytes) {
        fail(UiLanguage::text("配置文件过大。"));
        return false;
    }
    return importBytes(bytes);
}

void FloatingBallProfileSession::exportFile()
{
    const QByteArray bytes = exportBytes();
    if (bytes.isEmpty()) return;
    const QString path = QFileDialog::getSaveFileName(m_dialog, UiLanguage::text("导出 JSON 配置"),
        QStringLiteral("FloatingBall.json"), UiLanguage::text("JSON 配置 (*.json)"));
    if (path.isEmpty()) return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        fail(UiLanguage::text("无法写入配置文件：%1").arg(file.errorString()));
        return;
    }
    fail(UiLanguage::text("配置已导出。"));
}

void FloatingBallProfileSession::restoreDefaults()
{
    if (m_finished || !m_ball) return;
    editDiameter(60);
    editBall("idleOpacity", 0.82);
    editBall("activeOpacity", 0.94);
    for (const char *key : {"snapToEdge", "autoTuckFullscreen", "multiScreenEnabled",
                            "dockModeEnabled", "statusOrbMode", "crosshairPull"}) editBall(key, true);
    editBall("autoHide", false);
    editBall("quickFanActions", QJsonArray::fromStringList(FloatingBall::defaultOrbitActions()));
    m_draft.insert("orbFace", faceJson({}));
    const QJsonObject native{{"executable", QString()}, {"arguments", QJsonArray{}}};
    m_draft.insert("capture", QJsonObject{{"screenshot", native}, {"recording", native}});
    m_draft.insert("motion", QStringLiteral("system"));
    m_draft.insert("updates", QJsonObject{{"autoCheckUpdates", true}});
    loadEditors();
    m_editors.motion->setCurrentIndex(0);
    preview();
    fail(QString());
}

bool FloatingBallProfileSession::save()
{
    if (m_finished || !m_ball) return false;
    QJsonObject result;
    QJsonObject approvedCapture;
    if (!candidate(&result, true, &approvedCapture)) return false;
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    QString error;
    if (m_imported ? !Profile::apply(settings, result, &error, approvedCapture)
                   : !Profile::applyLocalEdit(settings, result, &error)) {
        fail(UiLanguage::text("无法保存配置：%1").arg(error));
        return false;
    }
    m_committed = true;
    ReleaseUpdateChecker::instance()->setAutoCheckUpdates(result.value("updates").toObject().value("autoCheckUpdates").toBool(true));
    const bool show = hadBeenShown() || m_ball->m_hasBeenShown || m_ball->isVisible()
        || (m_imported && m_dialog && m_dialog->isVisible());
    const bool userHiddenAll = m_original.first().userHiddenAll;
    m_ball->m_userHiddenAll = userHiddenAll;
    // Reload the canonical stored values. Never round imported numbers or run
    // nearest-edge snapping/savePreferences() over an imported placement.
    m_ball->loadPreferences();
    restorePlacement(m_ball);
    m_ball->statusMonitor()->setEnabled(m_ball->m_statusOrbMode);
    m_ball->syncScreenReplicas();
    QList<QPointer<FloatingBall>> balls{m_ball};
    for (FloatingBall *peer : m_ball->replicaBalls()) balls.append(peer);
    for (const auto &ball : balls) {
        if (!ball) continue;
        if (ball != m_ball) {
            ball->loadPreferences();
            ball->loadScreenPlacement();
        }
        ball->m_fullscreenTucked = ball->m_autoTuckFullscreen && ball->dockModel()->activeWindowFullscreen();
        ball->expandFromEdge();
        ball->adaptToScreen();
        if (ball->m_fullscreenTucked) ball->tuckToEdgeCapsule(false, false);
        ball->setToolTip(StatusOrbRenderer::buildTooltip(ball->statusMonitor()->snapshot(), ball->m_orbFaceConfig));
        ball->m_userHiddenAll = userHiddenAll;
        ball->setVisible(show && !ball->m_hiddenOnThisScreen && !userHiddenAll);
        if (!ball) continue;
        ball->refreshAttentionBearings();
        ball->refreshBallOpacity();
        ball->update();
        if (ball->m_fanOverlay) ball->m_fanOverlay->refreshLiveLayout();
    }
    finish();
    if (m_dialog) m_dialog->accept();
    return true;
}
