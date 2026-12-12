#include "screengeometry_p.h"
#include "floatingball.h"
#include "floatingball_profile.h"
#include "floatingwindow.h"
#include "capturecommands.h"
#include "capturesettings.h"
#include "motionpreferences.h"
#include "orbfacestudio.h"
#include "profile.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <cmath>
#include <cstdlib>
#include <functional>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

// Reuse the existing friend seam to exercise persistence/event paths without
// launching native surfaces, synthesizing outputs or changing host devices.
class MultiScreenTestPeer
{
public:
    struct Runtime {
        QRect geometry;
        StatusOrbRenderer::FaceConfig face;
        bool visible, edgeTucked, manualTucked, fullscreenTucked, hidden;
        double opacity, idleOpacity, activeOpacity;
        QString tooltip;
    };
    static Runtime runtime(const FloatingBall &ball) {
        return {ball.geometry(), ball.m_orbFaceConfig, ball.isVisible(), ball.m_edgeTucked,
                ball.m_manualTucked, ball.m_fullscreenTucked, ball.m_hiddenOnThisScreen,
                ball.m_ballOpacity, ball.m_idleOpacity, ball.m_activeOpacity, ball.toolTip()};
    }
    static bool sameRuntime(const FloatingBall &ball, const Runtime &before) {
        const auto after = runtime(ball);
        return after.geometry == before.geometry && after.face == before.face &&
               after.visible == before.visible && after.edgeTucked == before.edgeTucked &&
               after.manualTucked == before.manualTucked && after.fullscreenTucked == before.fullscreenTucked &&
               after.hidden == before.hidden && after.opacity == before.opacity &&
               after.idleOpacity == before.idleOpacity && after.activeOpacity == before.activeOpacity &&
               after.tooltip == before.tooltip;
    }
    static void save(FloatingBall &ball) { ball.savePreferences(); ball.saveScreenPlacement(); }
    static void reload(FloatingBall &ball) { ball.loadPreferences(); ball.loadScreenPlacement(); ball.adaptToScreen(); }
    static bool hidden(const FloatingBall &ball) { return ball.m_hiddenOnThisScreen; }
    static double fraction(const FloatingBall &ball) { return ball.m_verticalFraction; }
    static bool guarded(const FloatingBall &ball) { return ball.m_settingsOpen || ball.m_profileSession; }
    static void setOpacity(FloatingBall &ball, double value) {
        ball.m_opacityAnimation->stop(); ball.m_ballOpacity = value;
    }
    static FloatingBall *addReplica(FloatingBall &primary) {
        auto *replica = new FloatingBall(nullptr, primary.assignedScreen(), &primary);
        primary.m_screenReplicas.insert(primary.assignedScreen(), replica);
        return replica;
    }
    static void removeReplica(FloatingBall &primary) {
        const auto replica = primary.m_screenReplicas.take(primary.assignedScreen());
        if (replica) delete replica.data();
    }
};

namespace {
int checks = 0;
void check(bool ok, const char *message)
{
    ++checks;
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
bool near(double a, double b) { return std::abs(a - b) < 0.000001; }
QByteArray bytes(const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }
QVariantMap snapshot(QSettings &settings)
{
    settings.sync();
    QVariantMap result;
    for (const auto &key : settings.allKeys()) result.insert(key, settings.value(key));
    return result;
}
QJsonObject stored()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    QJsonObject result;
    QString error;
    check(Profile::read(settings, &result, &error), "read complete stored profile");
    return result;
}
QString screenKey(QScreen *screen)
{
    QString raw = screen ? screen->name().trimmed() : QString();
    if (raw.isEmpty() && screen) raw = screen->model().trimmed();
    if (raw.isEmpty()) return QStringLiteral("default");
    for (QChar &ch : raw)
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('-') && ch != QLatin1Char('_')) ch = QLatin1Char('_');
    return raw;
}
template<typename T> T *field(QDialog &dialog, const char *name)
{
    auto *widget = dialog.findChild<T *>(QLatin1String(name));
    check(widget != nullptr, name);
    return widget;
}
void interact(FloatingBall &ball, const std::function<void(QDialog &, FloatingBallProfileSession &)> &action)
{
    bool entered = false;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, [] { check(false, "Settings interaction must finish"); });
    watchdog.start(5000);
    QTimer::singleShot(0, &ball, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog && dialog->objectName() == QLatin1String("floatingballSettings"), "real Settings entry opens dialog");
        auto *session = dialog->findChild<FloatingBallProfileSession *>(QStringLiteral("settingsProfileSession"));
        check(session, "real Settings owns profile transaction");
        entered = true;
        action(*dialog, *session);
        check(!dialog->isVisible(), "interaction closes the real dialog");
    });
    ball.showSettings();
    watchdog.stop();
    check(entered, "Settings interaction ran");
}
QJsonObject imported(const QJsonObject &baseline, const QString &screen, const QString &tool)
{
    auto result = baseline;
    auto ball = result.value("ball").toObject();
    ball.insert("diameter", 78.375);
    ball.insert("idleOpacity", 0.2367);
    ball.insert("activeOpacity", 0.9364);
    ball.insert("ringCount", 7);
    ball.insert("dockModeEnabled", false);
    ball.insert("autoHide", true);
    ball.insert("crosshairPull", false);
    ball.insert("dockSide", FloatingBall::DockTop);
    ball.insert("verticalFraction", 0.123456);
    result.insert("ball", ball);
    auto face = result.value("orbFace").toObject();
    face.insert("accentTheme", QStringLiteral("ocean"));
    face.insert("centerMode", QStringLiteral("clock_single"));
    result.insert("orbFace", face);
    result.insert("screens", QJsonObject{
        {screen, QJsonObject{{"dockSide", FloatingBall::DockBottom}, {"verticalFraction", 1.0},
                             {"diameter", 79.625}, {"hidden", false}}},
        {"disconnected_output", QJsonObject{{"dockSide", FloatingBall::DockLeft}, {"verticalFraction", 0.0},
                                            {"diameter", 98.25}, {"hidden", true}}}});
    auto capture = result.value("capture").toObject();
    capture.insert("screenshot", QJsonObject{{"executable", tool},
                   {"arguments", QJsonArray{"--shot", "two words", "$(literal); | &", "", "繁體中文"}}});
    result.insert("capture", capture);
    result.insert("appearance", QJsonObject{{"panelTintOpacity", 0.218375}, {"panelBlurEnabled", true}});
    result.insert("updates", QJsonObject{{"autoCheckUpdates", false}});
    result.insert("motion", QStringLiteral("reduced"));
    result.insert("quickDeckMacros", QJsonArray{QJsonObject{{"name", "Review navigation"},
                      {"actions", QJsonArray{"back", "forward", "nextTab", "copy"}}}});
    return result;
}
void rejectWithEscape(QDialog &dialog)
{
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&dialog, &escape);
}
} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    check(QGuiApplication::platformName() == QLatin1String("offscreen"), "never test on native desktop");
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary INI settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.filePath("system"));
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "FloatingBall", "FloatingBall");
    settings.setFallbacksEnabled(false);
    settings.setValue("ball/ringLayoutVersion", 4);
    settings.setValue("ball/autoHideV4Migrated", true);
    settings.setValue("ball/diameter", 60.0);
    settings.setValue("ball/idleOpacity", 0.65);
    settings.setValue("ball/activeOpacity", 0.97);
    settings.setValue("ball/autoHide", false);
    settings.setValue("accessibility/motion", "full");
    settings.setValue("unrelated/keep", "sentinel");
    settings.setValue("appearance/panelTintOpacity", 0.731246);
    settings.setValue("appearance/panelBlurEnabled", false);
    const QString tool = temporary.filePath("private capture fixture.exe");
    QFile fixture(tool);
    check(fixture.open(QIODevice::WriteOnly), "create inert command fixture");
    fixture.write("metadata fixture only; never execute\n");
    fixture.close();
    check(fixture.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner),
          "make metadata fixture valid for command validation");
    // Stored trust belongs to the recording action and its exact executable/argv.
    // Reusing that pair for screenshots still requires explicit review.
    CaptureCommands::save(settings, CaptureCommands::Action::Recording, {tool, {QStringLiteral("--known")}});
    settings.sync();
    check(settings.status() == QSettings::NoError, "seed only temporary preferences");

    FloatingBall ball;
    ball.dockModel()->setOpenWindowsForTest({});
    ball.show();
    app.processEvents();
    const QRect originalGeometry = ball.geometry();
    const auto originalFace = ball.orbFaceConfig();
    const auto original = stored();
    const auto originalValues = snapshot(settings);
    const auto profileA = imported(original, screenKey(ball.assignedScreen()), tool);
    auto profileB = profileA;
    auto faceB = profileB.value("orbFace").toObject();
    faceB.insert("accentTheme", QStringLiteral("amber"));
    profileB.insert("orbFace", faceB);
    profileB.insert("appearance", QJsonObject{{"panelTintOpacity", 0.675421}, {"panelBlurEnabled", false}});
    auto screenB = profileB.value("screens").toObject();
    auto currentB = screenB.value(screenKey(ball.assignedScreen())).toObject();
    currentB.insert("diameter", 88.875);
    screenB.insert(screenKey(ball.assignedScreen()), currentB);
    profileB.insert("screens", screenB);

    // Real Settings entry, repeated imports, malformed/oversize rejection,
    // confirmation gating and rollback all operate on the same dialog/draft.
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(field<QPushButton>(dialog, "settingsImportProfile") &&
              field<QPushButton>(dialog, "settingsExportProfile"), "file actions exist without invoking I/O UI");
        check(field<QComboBox>(dialog, "settingsMotion")->currentData() == QStringLiteral("full"),
              "motion picker initializes saved token");
        check(session.importBytes(bytes(profileA)), "first import succeeds");
        check(ball.orbFaceConfig().accentTheme == StatusOrbRenderer::AccentTheme::Ocean &&
              ball.width() != originalGeometry.width(), "import previews appearance and actual orb geometry");
        check(near(ball.idleOpacity(), .2367) && near(ball.activeOpacity(), .9364), "preview retains precise independent opacities");
        check(MotionPreferences::reduced(), "motion import previews reduced effects");
        check(near(FloatingWindow::panelOpacity(), .218375) && FloatingWindow::panelBlurEnabled(),
              "import previews precise tint and enabled blur through effective getters");
        MultiScreenTestPeer::save(ball);
        ball.syncScreenReplicas();
        check(snapshot(settings) == originalValues, "preference and output paths cannot persist a preview");
        auto *path = field<QLineEdit>(dialog, "screenshotExecutable");
        auto *arguments = field<QPlainTextEdit>(dialog, "screenshotArguments");
        QStringList argv;
        check(path->text() == tool && CaptureCommands::parseArguments(arguments->toPlainText(), &argv) &&
              argv == QStringList{"--shot", "two words", "$(literal); | &", "", "繁體中文"},
              "editor exposes exact imported executable and argv");
        auto *review = field<QCheckBox>(dialog, "screenshotImportReview");
        check(!review->isHidden() && !review->isChecked(), "new command requires an unchecked explicit review");
        check(field<QCheckBox>(dialog, "recordingImportReview")->isHidden(), "known exact command bypasses review");
        check(snapshot(settings) == originalValues, "first import and preview never write active settings");
        review->setChecked(true);
        check(session.importBytes(bytes(profileB)), "second import succeeds");
        check(!review->isChecked(), "reimport invalidates prior approval even when the command is unchanged");
        check(ball.orbFaceConfig().accentTheme == StatusOrbRenderer::AccentTheme::Amber,
              "second import updates visible orb");
        check(near(FloatingWindow::panelOpacity(), .675421) && !FloatingWindow::panelBlurEnabled(),
              "second import replaces both appearance preview fields");
        const QRect previewGeometry = ball.geometry();
        const QByteArray draft = session.exportBytes();
        check(!draft.isEmpty(), "draft export validates without command activation or confirmation");
        const QString importPath = temporary.filePath("profile-input.json");
        QFile inputFile(importPath);
        check(inputFile.open(QIODevice::WriteOnly), "create bounded file import fixture");
        check(inputFile.write(bytes(profileB)) == bytes(profileB).size(), "write complete valid import fixture");
        inputFile.close();
        check(session.importPath(importPath), "regular file import uses bounded path reader");
        check(!session.importPath(temporary.path()), "directory rejected before reading");
#ifdef Q_OS_UNIX
        const QString fifoPath = temporary.filePath("profile-input.fifo");
        check(::mkfifo(QFile::encodeName(fifoPath).constData(), 0600) == 0, "create private FIFO fixture without writer");
        check(!session.importPath(fifoPath), "FIFO rejected before opening or waiting for a writer");
        check(!session.importPath(QStringLiteral("/dev/null")), "device rejected before reading");
#endif
        check(inputFile.open(QIODevice::WriteOnly | QIODevice::Truncate), "reuse private file as oversized fixture");
        check(inputFile.write(QByteArray(Profile::maxBytes + 1, ' ')) == Profile::maxBytes + 1,
              "write bounded oversized import fixture");
        inputFile.close();
        check(!session.importPath(importPath), "oversized regular file rejected without replacing draft");
        check(!session.importBytes("{malformed"), "malformed import rejected");
        check(!session.importBytes(QByteArray(Profile::maxBytes + 1, ' ')), "oversized injected import rejected");
        auto unsupported = profileA;
        unsupported.insert("schemaVersion", 2);
        check(!session.importBytes(bytes(unsupported)), "future schema rejected");
        auto invalidUpdates = profileA;
        invalidUpdates.insert("updates", QJsonObject{{"autoCheckUpdates", "false"}});
        check(!session.importBytes(bytes(invalidUpdates)) && snapshot(settings) == originalValues,
              "invalid update preference restore preserves stored preference and all settings");
        check(session.exportBytes() == draft && ball.geometry() == previewGeometry &&
              ball.orbFaceConfig().accentTheme == StatusOrbRenderer::AccentTheme::Amber,
              "rejected import preserves previous successful draft and live preview");
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.isVisible() && snapshot(settings) == originalValues,
              "unreviewed Save stays open and preserves initial active settings");
        check(!field<QLabel>(dialog, "screenshotError")->text().isEmpty(), "missing review reports inline error");
        field<QPushButton>(dialog, "settingsCancel")->click();
    });
    check(ball.geometry() == originalGeometry && ball.orbFaceConfig() == originalFace &&
          near(ball.idleOpacity(), .65) && near(ball.activeOpacity(), .97), "Cancel restores pre-dialog geometry, face and exact opacity");
    check(stored() == original && snapshot(settings) == originalValues, "Cancel after repeated imports preserves all active preferences");
    check(!MotionPreferences::reduced(), "Cancel clears motion preview to saved full mode");
    check(near(FloatingWindow::panelOpacity(), .731246) && !FloatingWindow::panelBlurEnabled(),
          "Cancel clears both tint and blur preview to saved appearance");

    for (bool closeWindow : {false, true}) {
        interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
            check(session.importBytes(bytes(closeWindow ? profileB : profileA)), "import before Escape/window close");
            if (closeWindow) dialog.close(); else rejectWithEscape(dialog);
        });
        check(ball.geometry() == originalGeometry && ball.orbFaceConfig() == originalFace &&
              snapshot(settings) == originalValues && !MotionPreferences::reduced() &&
              near(FloatingWindow::panelOpacity(), .731246) && !FloatingWindow::panelBlurEnabled(),
              "Escape and titlebar close roll back preview and preserve settings");
    }

    // Session destruction without QDialog::finished still rolls back exactly
    // once and releases global previews.
    const auto beforeDestroyedDialog = MultiScreenTestPeer::runtime(ball);
    {
        QDialog dialog;
        OrbFaceStudio studio(ball.statusMonitor(), ball.orbFaceConfig(), ball.width(), ball.statusOrbMode(), &dialog);
        CaptureSettings capture(settings, &dialog);
        QSpinBox diameter(&dialog), opacity(&dialog);
        diameter.setRange(FloatingBall::kMinDiameter, FloatingBall::kMaxDiameter);
        opacity.setRange(15, 100);
        QCheckBox snap(&dialog), fullscreen(&dialog), multiScreen(&dialog);
        QComboBox motion(&dialog);
        for (const QString &mode : {QStringLiteral("system"), QStringLiteral("reduced"), QStringLiteral("full")})
            motion.addItem(mode, mode);
        QLabel error(&dialog);
        FloatingBallProfileSession session(&ball, &dialog,
            {&studio, &capture, &diameter, &opacity, &snap, &fullscreen, &multiScreen, &motion, &error});
        check(session.importBytes(bytes(profileA)), "import draft before session destruction without dialog completion");
        check(near(FloatingWindow::panelOpacity(), .218375) && FloatingWindow::panelBlurEnabled(),
              "destruction case has an active appearance preview");
    }
    check(MultiScreenTestPeer::sameRuntime(ball, beforeDestroyedDialog) &&
          near(FloatingWindow::panelOpacity(), .731246) && !FloatingWindow::panelBlurEnabled() &&
          snapshot(settings) == originalValues && !MotionPreferences::reduced(),
          "destructor restores runtime and both previews without persisting or repeating rollback");

    const double beforeRepeatedFinishOpacity = MultiScreenTestPeer::runtime(ball).opacity;
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(profileA)), "import before repeated finish cleanup");
        dialog.reject();
        auto *motion = field<QComboBox>(dialog, "settingsMotion");
        motion->setCurrentIndex(motion->findData(QStringLiteral("reduced")));
        check(!MotionPreferences::reduced(), "finished editor signals cannot resurrect motion preview");
        // A completed transaction must not roll back unrelated runtime changes
        // or clear a later appearance preview when finished is emitted again.
        MultiScreenTestPeer::setOpacity(ball, .543219);
        FloatingWindow::previewPanelAppearance(.845678, true);
        const int rejected = QDialog::Rejected;
        check(QMetaObject::invokeMethod(&dialog, "finished", Qt::DirectConnection, Q_ARG(int, rejected)),
              "emit repeated dialog completion through Qt meta object");
    });
    check(near(MultiScreenTestPeer::runtime(ball).opacity, .543219) &&
          near(FloatingWindow::panelOpacity(), .845678) && FloatingWindow::panelBlurEnabled(),
          "repeated finished and session destruction cannot rollback or clear later previews");
    MultiScreenTestPeer::setOpacity(ball, beforeRepeatedFinishOpacity);
    FloatingWindow::clearPanelAppearancePreview();

    QPointer<FloatingBall> newReplica;
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(profileA)), "import before a replica appears");
        newReplica = MultiScreenTestPeer::addReplica(ball);
        check(newReplica && MultiScreenTestPeer::guarded(*newReplica), "new replica inherits active transaction persistence guard");
        MultiScreenTestPeer::save(*newReplica);
        check(snapshot(settings) == originalValues, "new replica cannot persist inherited preview state");
        dialog.reject();
    });
    check(newReplica && near(newReplica->idleOpacity(), .65) && near(newReplica->activeOpacity(), .97) &&
          newReplica->orbFaceConfig() == originalFace && !MultiScreenTestPeer::guarded(*newReplica) &&
          snapshot(settings) == originalValues, "Cancel reloads new replica from original store and releases its preview guard");
    MultiScreenTestPeer::removeReplica(ball);

    // Each orb has its own live geometry, tuck state, visibility and paint
    // opacity. Cancel restores that snapshot rather than reconstructing it from
    // the profile store or copying the primary orb over a replica.
    QPointer<FloatingBall> replica = MultiScreenTestPeer::addReplica(ball);
    replica->tuckToEdgeCapsule(true, false);
    replica->hide();
    replica->setToolTip(QStringLiteral("replica before settings"));
    MultiScreenTestPeer::setOpacity(*replica, .412345);
    const auto primaryRuntime = MultiScreenTestPeer::runtime(ball);
    const auto replicaRuntime = MultiScreenTestPeer::runtime(*replica);
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(profileA)), "preview all captured orbs");
        check(replica, "preview preserves captured replica ownership");
        MultiScreenTestPeer::save(ball);
        MultiScreenTestPeer::save(*replica);
        check(snapshot(settings) == originalValues, "primary and replica saves ignore preview values");
        check(!session.importBytes("{invalid second import"), "invalid repeated import keeps original all-orb snapshot");
        rejectWithEscape(dialog);
    });
    check(replica && MultiScreenTestPeer::sameRuntime(ball, primaryRuntime) &&
          MultiScreenTestPeer::sameRuntime(*replica, replicaRuntime),
          "Escape restores each orb's actual pre-dialog runtime including a hidden tucked replica");
    MultiScreenTestPeer::removeReplica(ball);
    check(near(FloatingWindow::panelOpacity(), .731246) && !FloatingWindow::panelBlurEnabled(),
          "all-orb Cancel restores both appearance getters after enabled-blur preview");

    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(profileA)), "import for confirmed Save");
        auto *review = field<QCheckBox>(dialog, "screenshotImportReview");
        review->setChecked(true);
        auto *arguments = field<QPlainTextEdit>(dialog, "screenshotArguments");
        const QString exactArguments = arguments->toPlainText();
        arguments->setPlainText(QStringLiteral("[\"changed\"]"));
        check(!review->isChecked(), "editing argv invalidates prior review");
        arguments->setPlainText(exactArguments);
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.isVisible() && snapshot(settings) == originalValues, "changed-then-restored argv still needs explicit review");
        review->setChecked(true);
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.result() == QDialog::Accepted, "confirmed Save accepts Settings");
    });
    check(stored() == profileA, "Save roundtrip preserves all imported fields including disconnected screens and macros");
    check(settings.value("unrelated/keep").toString() == QLatin1String("sentinel"), "Save preserves unrelated settings");
    check(near(ball.idleOpacity(), .2367) && near(ball.activeOpacity(), .9364) && ball.ringCount() == 7,
          "runtime reload uses saved independent opacities and shared ball preferences");
    const QRect workArea = ball.assignedScreen()->availableGeometry();
    const auto horizontalSpan = ScreenGeometry::span(workArea.x(), workArea.width(), ball.width());
    check(ball.x() == horizontalSpan.second && ball.geometry().bottom() == workArea.bottom(),
          "saved bottom-edge endpoint placement reloads without nearest snapping or fraction clamping");
    check(MotionPreferences::reduced(), "successful Save retains persisted motion after preview clears");
    check(near(FloatingWindow::panelOpacity(), .218375) && FloatingWindow::panelBlurEnabled() &&
          near(settings.value("appearance/panelTintOpacity").toDouble(), .218375) &&
          settings.value("appearance/panelBlurEnabled").toBool(),
          "Save commits precise tint and blur before clearing appearance preview");

    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(QJsonDocument::fromJson(session.exportBytes()).object() == profileA,
              "reopened editor preserves JSON precision despite integer widgets");
        field<QPushButton>(dialog, "settingsSave")->click();
    });
    check(stored() == profileA, "ordinary no-edit Save cannot overwrite imported numeric fields");

    // Trust is checked against commands configured before the dialog opened.
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        auto known = profileA;
        auto capture = known.value("capture").toObject();
        capture.insert("screenshot", capture.value("recording"));
        known.insert("capture", capture);
        check(session.importBytes(bytes(known)), "import previously configured path and argv in other action");
        check(!field<QCheckBox>(dialog, "screenshotImportReview")->isHidden() &&
              !field<QCheckBox>(dialog, "screenshotImportReview")->isChecked(),
              "recording trust never authorizes the same screenshot executable and argv");
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.isVisible() && stored() == profileA,
              "cross-action command requires its own approval before persistence");
        auto reversed = profileA;
        auto reversedCapture = reversed.value("capture").toObject();
        reversedCapture.insert("recording", reversedCapture.value("screenshot"));
        reversed.insert("capture", reversedCapture);
        check(session.importBytes(bytes(reversed)), "import screenshot command into recording row");
        check(field<QCheckBox>(dialog, "screenshotImportReview")->isHidden() &&
              !field<QCheckBox>(dialog, "recordingImportReview")->isHidden(),
              "screenshot trust never authorizes recording and unchanged same-action trust remains valid");
        auto changed = known;
        capture = changed.value("capture").toObject();
        capture.insert("screenshot", QJsonObject{{"executable", tool}, {"arguments", QJsonArray{"--different"}}});
        changed.insert("capture", capture);
        check(session.importBytes(bytes(changed)), "same executable with new argv imports as draft");
        check(!field<QCheckBox>(dialog, "screenshotImportReview")->isHidden() &&
              !field<QCheckBox>(dialog, "screenshotImportReview")->isChecked(), "trust requires exact argv as well as path");
        auto *review = field<QCheckBox>(dialog, "screenshotImportReview");
        review->setChecked(true);
        field<QPlainTextEdit>(dialog, "screenshotArguments")->setPlainText(QStringLiteral("[\"typed after import\"]"));
        check(!review->isChecked() && !review->isHidden(), "typing in an imported session invalidates the exact approval");
        review->setChecked(true);
        auto *path = field<QLineEdit>(dialog, "screenshotExecutable");
        path->setText(tool + QStringLiteral(".missing"));
        check(!review->isChecked(), "editing executable invalidates exact approval");
        path->setText(tool);
        check(!review->isChecked(), "restoring executable text does not restore stale approval");
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.isVisible() && stored() == profileA, "post-import local typing still requires explicit strict review");
        dialog.reject();
    });
    check(stored() == profileA, "cancel trusted/new-command review leaves stored profile intact");

    const QRect savedGeometry = ball.geometry();
    const auto savedFace = ball.orbFaceConfig();
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &) {
        field<QPushButton>(dialog, "settingsRestoreDefaults")->click();
        check(field<QComboBox>(dialog, "settingsMotion")->currentIndex() == 0,
              "restore defaults selects system motion");
        check(field<QLineEdit>(dialog, "screenshotExecutable")->text().isEmpty() &&
              field<QLineEdit>(dialog, "recordingExecutable")->text().isEmpty(), "restore defaults stages native capture");
        check(stored() == profileA, "restore defaults does not persist before Save");
        rejectWithEscape(dialog);
    });
    check(ball.geometry() == savedGeometry && ball.orbFaceConfig() == savedFace && stored() == profileA,
          "Cancel rolls back defaults preview to most recently committed profile");

    // An accepted compact profile must remain exportable even when pretty
    // printing adds enough whitespace to exceed the import byte limit.
    auto large = profileA;
    auto largeCapture = large.value("capture").toObject();
    QJsonArray manyArguments;
    for (int i = 0; i < 31; ++i) manyArguments.append(QString(8192, QLatin1Char('a')));
    manyArguments.append(QString());
    auto largeCommand = largeCapture.value("screenshot").toObject();
    largeCommand.insert("arguments", manyArguments);
    largeCapture.insert("screenshot", largeCommand);
    large.insert("capture", largeCapture);
    const qsizetype fill = Profile::maxBytes - 64 - bytes(large).size();
    check(fill >= 0 && fill <= 8192, "bounded argv fixture fits one final argument");
    manyArguments.replace(manyArguments.size() - 1, QString(fill, QLatin1Char('b')));
    largeCommand.insert("arguments", manyArguments);
    largeCapture.insert("screenshot", largeCommand);
    large.insert("capture", largeCapture);
    check(bytes(large).size() <= Profile::maxBytes &&
          QJsonDocument(large).toJson(QJsonDocument::Indented).size() > Profile::maxBytes,
          "fixture is valid compact JSON but oversized as indented JSON");
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(large)), "accept bounded compact profile");
        const QByteArray exported = session.exportBytes();
        check(!exported.isEmpty() && exported.size() <= Profile::maxBytes &&
              QJsonDocument::fromJson(exported).object() == large,
              "export falls back to compact while preserving every precise value");
        rejectWithEscape(dialog);
    });
    check(stored() == profileA, "large draft never persists on Cancel");

    // A never-imported Settings draft preserves the existing literal argv
    // contract, including local executables disallowed by untrusted imports.
    const QString localTool = temporary.filePath("sh.exe");
    QFile localFixture(localTool);
    check(localFixture.open(QIODevice::WriteOnly), "create inert local-only command fixture");
    localFixture.write("metadata only; never execute\n");
    localFixture.close();
    check(localFixture.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner),
          "make local-only fixture valid for CaptureCommands");
    const QStringList localArguments{QStringLiteral("literal\nnewline"), QStringLiteral("two words")};
    check(CaptureCommands::validate({localTool, localArguments}).isEmpty(), "local command remains valid under CaptureCommands");
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &) {
        field<QLineEdit>(dialog, "screenshotExecutable")->setText(localTool);
        field<QPlainTextEdit>(dialog, "screenshotArguments")->setPlainText(CaptureCommands::formatArguments(localArguments));
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.result() == QDialog::Accepted, "ordinary local typing saves without the untrusted import validator");
    });
    const auto localProfile = stored();
    check(localProfile.value("capture").toObject().value("screenshot").toObject().value("arguments").toArray() ==
          QJsonArray::fromStringList(localArguments), "local save preserves literal newline argv");
    QJsonObject rejectedLocal;
    QString validationError;
    check(!Profile::decode(bytes(localProfile), &rejectedLocal, &validationError),
          "local editor compatibility does not weaken strict untrusted import validation");
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &) {
        field<QSpinBox>(dialog, "ballDiameter")->setValue(81);
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.result() == QDialog::Accepted, "unrelated local edit preserves a pre-existing local-only command");
    });
    check(CaptureCommands::load(settings, CaptureCommands::Action::Screenshot).arguments == localArguments &&
          near(ball.idleOpacity(), .2367) && near(ball.activeOpacity(), .9364),
          "unrelated local edit preserves legacy argv and independent precise opacity");
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &) {
        field<QSpinBox>(dialog, "ballOpacity")->setValue(50);
        check(near(ball.idleOpacity(), .5) && near(ball.activeOpacity(), .62),
              "explicit opacity edits use the original idle plus twelve percent active rule");
        field<QPushButton>(dialog, "settingsSave")->click();
    });
    check(near(ball.idleOpacity(), .5) && near(ball.activeOpacity(), .62), "local opacity rule commits exactly");

    // Direct CaptureSettings users retain the same local-only compatibility.
    QSettings directSettings(temporary.filePath("direct-capture.ini"), QSettings::IniFormat);
    CaptureSettings directCapture(directSettings);
    auto *directPath = directCapture.findChild<QLineEdit *>(QStringLiteral("screenshotExecutable"));
    auto *directArgs = directCapture.findChild<QPlainTextEdit *>(QStringLiteral("screenshotArguments"));
    check(directPath && directArgs, "direct command editor fields exist");
    directPath->setText(localTool);
    directArgs->setPlainText(CaptureCommands::formatArguments(localArguments));
    QJsonObject directProfile, directApprovals;
    check(directCapture.profile(&directProfile, true, &directApprovals) &&
          directApprovals.value("screenshot") == directProfile.value("screenshot") &&
          !directApprovals.contains("recording"), "local approvals contain validated commands for the exact action only");
    directArgs->setPlainText(QStringLiteral("[1]"));
    check(!directCapture.profile(&directProfile, true, &directApprovals) && directApprovals.isEmpty(),
          "invalid row never emits partially collected or stale command approvals");
    directArgs->setPlainText(CaptureCommands::formatArguments(localArguments));
    check(directCapture.saveTo(directSettings) &&
          CaptureCommands::load(directSettings, CaptureCommands::Action::Screenshot).arguments == localArguments,
          "direct CaptureSettings save preserves local literal argv");

    // Restore the complete imported baseline for independent placement cases.
    check(Profile::applyLocalEdit(settings, profileA, &validationError), "restore isolated baseline settings");
    MultiScreenTestPeer::reload(ball);
    const QString placementPrefix = QStringLiteral("screens/") + screenKey(ball.assignedScreen()) + QLatin1Char('/');
    for (double endpoint : {0.0, 1.0}) {
        settings.setValue(placementPrefix + "verticalFraction", endpoint);
        settings.setValue("ball/verticalFraction", endpoint);
        settings.sync();
        MultiScreenTestPeer::reload(ball);
        check(near(MultiScreenTestPeer::fraction(ball), endpoint), "screen placement reload preserves both exact corner fractions");
    }
    settings.setValue(placementPrefix + "hidden", true);
    settings.sync();
    MultiScreenTestPeer::reload(ball);
    check(MultiScreenTestPeer::hidden(ball), "seed stored per-screen hidden state");
    auto withoutScreen = profileA;
    auto remainingScreens = withoutScreen.value("screens").toObject();
    remainingScreens.remove(screenKey(ball.assignedScreen()));
    withoutScreen.insert("screens", remainingScreens);
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &session) {
        check(session.importBytes(bytes(withoutScreen)), "import profile that removes active screen preference");
        field<QPushButton>(dialog, "settingsSave")->click();
    });
    check(!MultiScreenTestPeer::hidden(ball), "removed screen preference clears stale runtime hidden flag");
    check(Profile::applyLocalEdit(settings, profileA, &validationError), "restore baseline after placement cases");
    MultiScreenTestPeer::reload(ball);

    // A read failure caused by one invalid stored capture row must preserve
    // unrelated raw preferences while the user repairs that row locally.
    settings.setValue("capture/recording/arguments", QStringLiteral("[7]"));
    settings.sync();
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &) {
        field<QPushButton>(dialog, "recordingReset")->click();
        field<QSpinBox>(dialog, "ballDiameter")->setValue(82);
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.result() == QDialog::Accepted, "repair one invalid local command without resetting all settings");
    });
    const auto repaired = stored();
    auto expectedRepair = profileA;
    // This screen has an override. Editing it preserves the global diameter.
    auto repairedScreens = expectedRepair.value("screens").toObject();
    auto repairedScreen = repairedScreens.value(screenKey(ball.assignedScreen())).toObject();
    repairedScreen.insert("diameter", 82);
    repairedScreens.insert(screenKey(ball.assignedScreen()), repairedScreen);
    expectedRepair.insert("screens", repairedScreens);
    auto repairedCapture = expectedRepair.value("capture").toObject();
    repairedCapture.insert("recording", QJsonObject{{"executable", QString()}, {"arguments", QJsonArray{}}});
    expectedRepair.insert("capture", repairedCapture);
    check(repaired == expectedRepair, "fallback repair preserves screens, macros, appearance and untouched precise local values");
    check(Profile::applyLocalEdit(settings, profileA, &validationError), "restore baseline after fallback repair");
    MultiScreenTestPeer::reload(ball);

    // Invalid capture editors keep the real Settings open and never partially
    // save other profile fields; explicit defaults can repair the stored row.
    settings.setValue("capture/recording/arguments", QStringLiteral("[7]"));
    settings.sync();
    const auto invalidStored = snapshot(settings);
    interact(ball, [&](QDialog &dialog, FloatingBallProfileSession &) {
        field<QSpinBox>(dialog, "ballOpacity")->setValue(50);
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.isVisible() && snapshot(settings) == invalidStored, "invalid stored row blocks all Settings writes");
        field<QPushButton>(dialog, "settingsRestoreDefaults")->click();
        field<QPushButton>(dialog, "settingsSave")->click();
        check(dialog.result() == QDialog::Accepted, "explicit defaults repair invalid stored capture settings");
    });
    check(settings.value("accessibility/motion").toString() == QLatin1String("system") &&
          CaptureCommands::load(settings, CaptureCommands::Action::Screenshot).executable.isEmpty() &&
          CaptureCommands::load(settings, CaptureCommands::Action::Recording).executable.isEmpty(),
          "defaults save native capture and staged system motion together");
    check(stored().value("quickDeckMacros") == profileA.value("quickDeckMacros"), "capture repair preserves macros");
    ball.hide();
    QTextStream(stdout) << "PASS: " << checks << " profile Settings interaction checks\n";
    return 0;
}
