#include "floatingball.h"
#include "floatingball_profile.h"
#include "floatingwindow.h"
#include "motionpreferences.h"
#include "multiscreen-fixture.h"
#include "profile.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QVariantMap>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>

// Standalone, argument-free executable: link floatingball-core, Qt6::Widgets,
// Qt6::GuiPrivate and tests/multiscreen-fixture.cpp. Never run on a native QPA.
// The existing friend exposes observations and one private production action;
// it never repairs geometry, fabricates replicas or restores a timer itself.
class MultiScreenTestPeer
{
public:
    static QTimer *idleTimer(const FloatingBall &ball) { return ball.m_idleTimer; }
    static QRect bounds(const FloatingBall &ball) { return ball.m_screenBounds; }
    static qreal preferredDiameter(const FloatingBall &ball) { return ball.m_preferredDiameter; }
    static qreal fraction(const FloatingBall &ball) { return ball.m_verticalFraction; }
    static bool hidden(const FloatingBall &ball) { return ball.m_hiddenOnThisScreen; }
    static bool globallyHidden(const FloatingBall &ball) { return ball.m_userHiddenAll; }
    static bool outputIdle(const FloatingBall &ball)
    {
        return !ball.m_screenAdaptationPending
            && (!ball.m_outputRecoveryTimer || !ball.m_outputRecoveryTimer->isActive())
            && (!ball.m_outputSettleTimer || !ball.m_outputSettleTimer->isActive());
    }
    static void hideOnScreen(FloatingBall &ball) { ball.setHiddenOnThisScreen(true); }
};

namespace {
int checks = 0;
constexpr int idleInterval = 2200;
const QString primaryName = QStringLiteral("profile-primary-2x");
const QString secondaryName = QStringLiteral("profile-secondary-1_5x");
const QString addedName = QStringLiteral("profile-added-1x");

void check(bool ok, const char *message)
{
    ++checks;
    // Opt in before launch to locate unexpected fixture failures or hangs.
    static const bool trace = qEnvironmentVariableIsSet("FLOATINGBALL_PROFILE_SCREENS_TRACE");
    if (trace) {
        std::fprintf(stderr, "CHECK %d [%s]: %s\n", checks, ok ? "OK" : "FAIL", message);
        std::fflush(stderr);
    }
    if (!ok) {
        std::fprintf(stderr, "FAIL %d: %s\n", checks, message);
        std::exit(1);
    }
}

bool near(qreal a, qreal b) { return std::abs(a - b) < 0.000001; }

// Pump nested event loops in short slices so screen signals, zero-shot screen
// adaptation and both output-recovery timers really run. No fixed 480ms sleep.
bool until(const std::function<bool()> &condition, int timeout = 2500)
{
    QElapsedTimer elapsed;
    elapsed.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        if (condition()) return true;
        QEventLoop slice;
        QTimer::singleShot(5, &slice, &QEventLoop::quit);
        slice.exec();
    } while (elapsed.elapsed() < timeout);
    return condition();
}

QByteArray bytes(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject storedProfile()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setFallbacksEnabled(false);
    settings.sync();
    QJsonObject result;
    QString error;
    check(Profile::read(settings, &result, &error), "Profile::read supplies the complete schema baseline");
    return result;
}

struct DiskSnapshot {
    QVariantMap values;
    QByteArray file;
    bool operator==(const DiskSnapshot &other) const
    {
        return values == other.values && file == other.file;
    }
};

DiskSnapshot diskSnapshot()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setFallbacksEnabled(false);
    settings.sync();
    check(settings.status() == QSettings::NoError, "isolated settings sync succeeds");
    DiskSnapshot result;
    for (const QString &key : settings.allKeys()) result.values.insert(key, settings.value(key));
    QFile file(settings.fileName());
    check(file.open(QIODevice::ReadOnly), "read the actual isolated INI disk snapshot");
    result.file = file.readAll();
    check(file.error() == QFileDevice::NoError, "read complete isolated INI bytes");
    return result;
}

QJsonObject placement(int side, double fraction, double diameter, bool hidden = false)
{
    return {{"dockSide", side}, {"verticalFraction", fraction},
            {"diameter", diameter}, {"hidden", hidden}};
}

void seedSettings(bool autoHide)
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setFallbacksEnabled(false);
    settings.clear();
    settings.setValue("ball/ringLayoutVersion", 4);
    settings.setValue("ball/autoHideV4Migrated", true);
    settings.setValue("ball/diameter", 60.25);
    settings.setValue("ball/idleOpacity", 0.71);
    settings.setValue("ball/activeOpacity", 0.96);
    settings.setValue("ball/ringCount", 3);
    settings.setValue("ball/multiScreenEnabled", true);
    settings.setValue("ball/dockModeEnabled", false);
    settings.setValue("ball/statusOrbMode", false);
    settings.setValue("ball/snapToEdge", true);
    settings.setValue("ball/autoHide", autoHide);
    settings.setValue("ball/autoTuckFullscreen", false);
    settings.setValue("accessibility/motion", "full");
    settings.setValue("appearance/panelTintOpacity", 0.73125);
    settings.setValue("appearance/panelBlurEnabled", false);
    settings.setValue("unrelated/keep", "profile-screens-sentinel");
    const QJsonObject screens{
        {primaryName, placement(FloatingBall::DockBottom, 1.0, 93.375)},
        {secondaryName, placement(FloatingBall::DockRight, 0.73, 77.625)},
        // This disconnected record must be used if its output appears in a preview.
        {addedName, placement(FloatingBall::DockLeft, 0.27, 81.625)}};
    for (auto screen = screens.begin(); screen != screens.end(); ++screen) {
        const auto fields = screen.value().toObject();
        for (auto field = fields.begin(); field != fields.end(); ++field)
            settings.setValue("screens/" + screen.key() + '/' + field.key(), field.value().toVariant());
    }
    settings.sync();
    check(settings.status() == QSettings::NoError, "seed only isolated INI preferences");
}

FloatingBall *replicaOn(FloatingBall &primary, QScreen *screen)
{
    for (FloatingBall *replica : primary.replicaBalls())
        if (replica->assignedScreen() == screen) return replica;
    return nullptr;
}

bool insideLiveWorkArea(const FloatingBall &ball)
{
    QScreen *screen = ball.assignedScreen();
    return QGuiApplication::screens().contains(screen) && FloatingWindow::isValidScreen(screen)
        && MultiScreenTestPeer::bounds(ball) == screen->availableGeometry()
        && screen->availableGeometry().contains(ball.geometry());
}

struct Rig {
    MultiScreenFixture fixture;
    SimulatedScreen *first;
    SimulatedScreen *second;
    std::unique_ptr<FloatingBall> primary;

    explicit Rig(bool autoHide = false)
    {
        first = fixture.add(primaryName, QRect(-2400, -1600, 2048, 1280), 2, 64);
        second = fixture.add(secondaryName, QRect(1600, -1600, 1920, 1200), 1.5, 48);
        check(until([&] { return QGuiApplication::primaryScreen() == first->screen(); }),
              "QPA synthetic output becomes the real primary QScreen");
        check(near(first->screen()->devicePixelRatio(), 2)
                  && first->screen()->geometry().size() == QSize(1024, 640),
              "DPR environment cannot change the synthetic logical-size fixture");
        check(near(second->screen()->devicePixelRatio(), 1.5), "secondary is a real fractional-DPR QScreen");
        seedSettings(autoHide);
        primary = std::make_unique<FloatingBall>(nullptr, first->screen());
        primary->dockModel()->setOpenWindowsForTest({});
        primary->show();
        check(until([&] {
            auto *replica = replicaOn(*primary, second->screen());
            return MultiScreenTestPeer::outputIdle(*primary) && insideLiveWorkArea(*primary)
                && primary->isVisible() && replica && replica->isVisible()
                && primary->replicaBalls().size() == QGuiApplication::screens().size() - 1;
        }), "visible primary and actual per-output replicas finish initial recovery");
    }
};

template<typename T> T *field(QDialog &dialog, const char *name)
{
    auto *result = dialog.findChild<T *>(QLatin1String(name));
    check(result != nullptr, name);
    return result;
}

void interact(FloatingBall &entry,
              const std::function<void(QDialog &, FloatingBallProfileSession &)> &action)
{
    bool entered = false;
    const int entryLoopLevel = QThread::currentThread()->loopLevel();
    QTimer interactionTimer;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, [] { check(false, "real Settings interaction finishes"); });
    watchdog.start(10000);
    QObject::connect(&interactionTimer, &QTimer::timeout, &interactionTimer, [&] {
        // show/polish/screen handling can dispatch timers before exec() starts
        // its nested loop. Closing there would let exec() open the dialog again.
        if (entered || QThread::currentThread()->loopLevel() <= entryLoopLevel) return;
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || !dialog->isVisible()) return;
        check(dialog->objectName() == QLatin1String("floatingballSettings"),
              "FloatingBall::showSettings opens the real modal dialog");
        auto *session = dialog->findChild<FloatingBallProfileSession *>(QStringLiteral("settingsProfileSession"));
        check(session != nullptr, "real Settings owns a FloatingBallProfileSession");
        entered = true;
        interactionTimer.stop(); // action() pumps events; never dispatch it twice.
        const QPointer<QDialog> liveDialog(dialog);
        action(*dialog, *session);
        // Re-read live state after child updates and any queued close handling.
        // Only the action's production Cancel/Save handler may close Settings.
        check(until([&] { return !liveDialog || !liveDialog->isVisible(); }),
              "production Settings action closes the dialog");
    });
    interactionTimer.start(5);
    entry.showSettings();
    interactionTimer.stop();
    watchdog.stop();
    check(entered, "scheduled interaction entered Settings");
}

QJsonObject previewProfile(const QJsonObject &baseline)
{
    auto result = baseline;
    auto ball = result.value("ball").toObject();
    ball.insert("diameter", 69.25);
    ball.insert("idleOpacity", 0.25);
    ball.insert("activeOpacity", 0.87);
    ball.insert("ringCount", 7);
    result.insert("ball", ball);
    auto screens = result.value("screens").toObject();
    for (auto screen = screens.begin(); screen != screens.end(); ++screen)
        screen.value() = placement(FloatingBall::DockTop, 0.05, 107.625);
    result.insert("screens", screens);
    result.insert("motion", "reduced");
    result.insert("appearance", QJsonObject{{"panelTintOpacity", 0.21875}, {"panelBlurEnabled", true}});
    auto face = result.value("orbFace").toObject();
    face.insert("accentTheme", "ocean");
    result.insert("orbFace", face);
    return result;
}

void cancelAcrossTopology(bool unplug)
{
    Rig rig;
    auto &ball = *rig.primary;
    const auto original = storedProfile();
    const auto disk = diskSnapshot();
    const auto originalFace = ball.orbFaceConfig();
    const QRect oldGeometry = ball.geometry();
    QPointer<QScreen> removedScreen = rig.first->screen();
    QPointer<FloatingBall> addedReplica;
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(previewProfile(original))), "import a complete profile before topology changes");
        check(MotionPreferences::reduced() && ball.ringCount() == 7 && near(ball.idleOpacity(), 0.25),
              "topology changes occur during an observable real profile preview");
        if (unplug) {
            // Announce the surviving synthetic display as primary, then really
            // remove the original QPlatformScreen (not just the orb assignment).
            QWindowSystemInterface::handlePrimaryScreenChanged(rig.second->screen()->handle());
            rig.fixture.remove(rig.first);
            check(until([&] {
                return removedScreen.isNull() && ball.assignedScreen() == rig.second->screen()
                    && insideLiveWorkArea(ball) && MultiScreenTestPeer::outputIdle(ball);
            }), "unplug during preview completes actual production output recovery");
        } else {
            rig.first->change(QRect(-2400, -1600, 1600, 960), 128);
            check(until([&] {
                return rig.first->screen()->geometry().size() == QSize(800, 480)
                    && insideLiveWorkArea(ball) && MultiScreenTestPeer::outputIdle(ball);
            }), "work-area change during preview reaches real QScreen and orb adaptation");
        }
        check(!ball.assignedScreen()->availableGeometry().contains(oldGeometry),
              "old pre-dialog rectangle is invalid in the recovered work area");
        auto *added = rig.fixture.add(addedName, QRect(3400, -1600, 1280, 800), 1, 32);
        check(until([&] {
            addedReplica = replicaOn(ball, added->screen());
            return addedReplica && addedReplica->isVisible() && insideLiveWorkArea(*addedReplica)
                && MultiScreenTestPeer::outputIdle(ball);
        }), "screenAdded during preview creates a real replica through production recovery");
        check(session.importBytes(bytes(previewProfile(original))), "repeat import also previews the newly added replica");
        check(addedReplica->ringCount() == 7 && near(addedReplica->idleOpacity(), 0.25)
                  && near(MultiScreenTestPeer::preferredDiameter(*addedReplica), 107.625),
              "new replica has preview shared preferences and placement to roll back");
        check(diskSnapshot() == disk, "preview and topology recovery preserve every stored key and INI byte");
        // Drain topology timers BEFORE Cancel, so a leftover recovery timeout
        // cannot accidentally conceal restoring a stale pre-dialog rectangle.
        check(until([&] { return MultiScreenTestPeer::outputIdle(ball); }), "no old topology recovery remains at Cancel");
        field<QPushButton>(dialog, "settingsCancel")->click();
    });
    check(until([&] { return insideLiveWorkArea(ball) && MultiScreenTestPeer::outputIdle(ball); }),
          "Cancel keeps primary inside an existing valid current work area");
    check(ball.isVisible() && !MultiScreenTestPeer::globallyHidden(ball), "Cancel preserves primary visibility");
    check(addedReplica && addedReplica->isVisible() && insideLiveWorkArea(*addedReplica),
          "new output replica survives Cancel visibly in its own valid work area");
    const auto savedAdded = original.value("screens").toObject().value(addedName).toObject();
    check(near(MultiScreenTestPeer::preferredDiameter(*addedReplica), savedAdded.value("diameter").toDouble())
              && addedReplica->dockSide() == savedAdded.value("dockSide").toInt()
              && near(MultiScreenTestPeer::fraction(*addedReplica), savedAdded.value("verticalFraction").toDouble())
              && MultiScreenTestPeer::hidden(*addedReplica) == savedAdded.value("hidden").toBool(),
          "new replica restores its original saved per-screen diameter, edge, fraction and hidden flag");
    for (FloatingBall *orb : QList<FloatingBall *>{&ball, addedReplica.data()}) {
        check(orb->ringCount() == 3 && near(orb->idleOpacity(), 0.71) && near(orb->activeOpacity(), 0.96)
                  && orb->orbFaceConfig() == originalFace && !orb->autoHideEnabled(),
              "Cancel restores original shared runtime preferences on primary and new replica");
    }
    check(!MotionPreferences::reduced() && near(FloatingWindow::panelOpacity(), 0.73125)
              && !FloatingWindow::panelBlurEnabled(), "Cancel restores original motion and panel appearance");
    check(storedProfile() == original && diskSnapshot() == disk,
          "Cancel leaves original disk profile, motion, shared and all screen placements byte-for-byte intact");
}

void enterThenLeave(FloatingBall &ball)
{
    const QPointF local(ball.rect().center());
    QEnterEvent enter(local, local, ball.mapToGlobal(local.toPoint()));
    QCoreApplication::sendEvent(&ball, &enter);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(&ball, &leave);
}

void idleIntervalAfterCancel()
{
    Rig rig(true);
    auto &ball = *rig.primary;
    const auto original = storedProfile();
    const auto disk = diskSnapshot();
    QTimer *timer = MultiScreenTestPeer::idleTimer(ball);
    check(ball.autoHideEnabled() && !ball.isEdgeTucked(), "idle regression starts with expanded auto-hide orb");
    enterThenLeave(ball);
    check(timer->isActive() && timer->interval() == idleInterval, "production pointer leave arms configured 2200ms idle timer");
    // Consume a substantial part of the real interval, with no exact elapsed
    // millisecond assertion. start(remaining) would now be unmistakably shorter.
    check(until([&] {
        return timer->isActive() && timer->remainingTime() > 0 && timer->remainingTime() <= 1300;
    }, 1900), "idle timer is partially elapsed before opening Settings");
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(previewProfile(original))), "import while partially elapsed idle timer is suspended");
        field<QPushButton>(dialog, "settingsCancel")->click();
    });
    check(ball.autoHideEnabled(), "Cancel retains configured auto-hide behavior");
    enterThenLeave(ball);
    check(timer->isActive() && timer->interval() == idleInterval,
          "next production rearm after Cancel still uses 2200ms, not the old remaining duration");
    check(storedProfile() == original && diskSnapshot() == disk, "idle rollback never changes persisted preferences");
}

void effectiveDiameterEditors()
{
    Rig rig;
    auto &ball = *rig.primary;
    const auto original = storedProfile();
    const auto disk = diskSnapshot();
    const auto screen = original.value("screens").toObject().value(primaryName).toObject();
    const int effective = qRound(screen.value("diameter").toDouble());
    const int global = qRound(original.value("ball").toObject().value("diameter").toDouble());
    check(global != effective && ball.screenScale() < 1 && near(ball.assignedScreen()->devicePixelRatio(), 2),
          "diameter fixture distinguishes global, per-screen, scaled widget and backing-pixel sizes");
    check(ball.width() != effective && qRound(ball.width() * ball.assignedScreen()->devicePixelRatio()) != effective,
          "initial effective logical preference differs from both rendered widths");
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        auto *diameter = field<QSpinBox>(dialog, "ballDiameter");
        check(diameter->value() == effective, "initial ballDiameter displays rounded per-screen effective logical diameter");
        const auto imported = previewProfile(original);
        check(session.importBytes(bytes(imported)), "import different global and screen-override diameters");
        const int importedEffective = qRound(imported.value("screens").toObject().value(primaryName)
                                                .toObject().value("diameter").toDouble());
        check(importedEffective != qRound(imported.value("ball").toObject().value("diameter").toDouble())
                  && ball.width() != importedEffective
                  && qRound(ball.width() * ball.assignedScreen()->devicePixelRatio()) != importedEffective,
              "import keeps all diameter interpretations observably different");
        check(diameter->value() == importedEffective,
              "imported ballDiameter displays rounded current-screen override, independent of rendered DPI width");
        check(QJsonDocument::fromJson(session.exportBytes()).object() == imported,
              "presentational rounding preserves both precise global and per-screen JSON diameters");
        field<QPushButton>(dialog, "settingsCancel")->click();
    });
    check(storedProfile() == original && diskSnapshot() == disk, "diameter editor Cancel preserves precise stored values");
}

void saveUnhiddenPrimaryFromReplica()
{
    Rig rig;
    auto &ball = *rig.primary;
    const auto savedVisible = storedProfile();
    QPointer<FloatingBall> secondary = replicaOn(ball, rig.second->screen());
    check(ball.isVisible() && secondary && secondary->isVisible(), "visibility regression starts with visible real primary and secondary");
    MultiScreenTestPeer::hideOnScreen(ball);
    check(!ball.isVisible() && MultiScreenTestPeer::hidden(ball) && secondary->isVisible()
              && !MultiScreenTestPeer::globallyHidden(ball),
          "setHiddenOnThisScreen(true) hides only the primary, with global visibility still enabled");
    check(storedProfile().value("screens").toObject().value(primaryName).toObject().value("hidden").toBool(),
          "production per-screen hide persists before Settings is opened");
    interact(*secondary, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(dialog.parentWidget() == &ball, "visible real replica forwards Settings to its hidden primary");
        check(session.importBytes(bytes(savedVisible)), "import saved complete profile that un-hides the primary");
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.result() == QDialog::Accepted, "real Settings Save accepts un-hiding import");
    });
    check(until([&] {
        if (!ball.isVisible() || MultiScreenTestPeer::hidden(ball) || MultiScreenTestPeer::globallyHidden(ball)
            || !insideLiveWorkArea(ball) || !MultiScreenTestPeer::outputIdle(ball)) return false;
        for (FloatingBall *replica : ball.replicaBalls()) {
            if (!MultiScreenTestPeer::hidden(*replica) && (!replica->isVisible() || !insideLiveWorkArea(*replica)))
                return false;
        }
        return ball.replicaBalls().size() == QGuiApplication::screens().size() - 1;
    }), "Save through visible replica restores primary and every allowed replica when globally visible");
    check(secondary && secondary->isVisible(), "existing visible secondary remains visible after Save");
    check(storedProfile() == savedVisible, "Save commits the complete original visible profile without rounding placement");
}
} // namespace

int main(int argc, char **argv)
{
    check(argc == 1, "profile screen regression executable takes no CLI arguments");
    // Create isolation BEFORE QApplication or any production singleton can read
    // preferences. QTemporaryDir avoids host-volume/build-root assumptions.
    QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/floatingball-profile-screens-XXXXXX"));
    check(temporary.isValid(), "create isolated temporary test root");
    const QDir root(temporary.path());
    for (const char *name : {"config", "system", "cache", "data", "state", "runtime"})
        check(root.mkpath(QLatin1String(name)), "create isolated settings and XDG directories");
    check(QFile::setPermissions(root.filePath("runtime"), QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                        | QFileDevice::ExeOwner), "private XDG runtime directory");
    qputenv("XDG_CONFIG_HOME", root.filePath("config").toUtf8());
    qputenv("XDG_CONFIG_DIRS", root.filePath("system").toUtf8());
    qputenv("XDG_CACHE_HOME", root.filePath("cache").toUtf8());
    qputenv("XDG_DATA_HOME", root.filePath("data").toUtf8());
    qputenv("XDG_DATA_DIRS", root.filePath("data").toUtf8());
    qputenv("XDG_STATE_HOME", root.filePath("state").toUtf8());
    qputenv("XDG_RUNTIME_DIR", root.filePath("runtime").toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("config"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("system"));
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_STYLE_OVERRIDE", "Fusion");
    qputenv("QT_SCALE_FACTOR", "1");
    qputenv("QT_SCREEN_SCALE_FACTORS", "");
    qputenv("QT_ENABLE_HIGHDPI_SCALING", "1");
    qputenv("QT_SCALE_FACTOR_ROUNDING_POLICY", "PassThrough");
    qunsetenv("QT_DEVICE_PIXEL_RATIO");
    qunsetenv("QT_USE_PHYSICAL_DPI");
    qunsetenv("QT_FONT_DPI");
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    check(QGuiApplication::platformName() == QLatin1String("offscreen"), "never create native desktop surfaces");
    cancelAcrossTopology(false);
    cancelAcrossTopology(true);
    idleIntervalAfterCancel();
    effectiveDiameterEditors();
    saveUnhiddenPrimaryFromReplica();
    std::printf("PASS: %d profile screen regression checks\n", checks);
    return 0;
}
