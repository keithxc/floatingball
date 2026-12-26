#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QList>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <QSettings>
#include <QJsonArray>
#include <QJsonDocument>
#include "profile.h"
#include "profile_json_p.h"
#include "floatingwindow.h"
#include "statusorbrenderer.h"

class FloatingBall;
class QScreen;
class QDialog;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QLabel;
class OrbFaceStudio;
class CaptureSettings;

// A Settings transaction: the original runtime snapshot never changes when a
// second profile is imported. Only save() touches the active preferences.
class FloatingBallProfileSession final : public QObject {
    Q_OBJECT
public:
    struct Editors {
        OrbFaceStudio *studio;
        CaptureSettings *capture;
        QSpinBox *diameter;
        QSpinBox *opacity;
        QCheckBox *snap;
        QCheckBox *fullscreen;
        QCheckBox *multiScreen;
        QComboBox *motion;
        QLabel *error;
        QCheckBox *autoCheckUpdates = nullptr;
    };
    FloatingBallProfileSession(FloatingBall *ball, QDialog *dialog, Editors editors);
    ~FloatingBallProfileSession() override;
    bool importBytes(const QByteArray &bytes);
    QByteArray exportBytes();
    bool importPath(const QString &path);
    void importFile();
    void exportFile();
    void restoreDefaults();
    bool save();

private:
    friend class FloatingBall;
    struct TimerState {
        bool active = false;
        int interval = 0;
        explicit TimerState(QTimer *timer = nullptr)
            : active(timer && timer->isActive()), interval(timer ? timer->interval() : 0) {}
        void restore(QTimer *timer) const {
            if (!timer) return;
            timer->stop();
            timer->setInterval(interval);
            if (active) timer->start();
        }
    };
    struct Output {
        QPointer<QScreen> screen;
        QRect geometry, available;
        qreal dpi, dpr;
        bool unchanged() const {
            return screen && QGuiApplication::screens().contains(screen.data())
                && FloatingWindow::isValidScreen(screen)
                && screen->geometry() == geometry && screen->availableGeometry() == available
                && screen->logicalDotsPerInch() == dpi && screen->devicePixelRatio() == dpr;
        }
    };
    struct Runtime {
        QPointer<FloatingBall> ball;
        QJsonObject values;
        StatusOrbRenderer::FaceConfig face;
        QRect geometry, expandedGeometry, screenBounds;
        QPointer<QScreen> currentScreen, assignedScreen;
        qreal ballOpacity, screenScale;
        bool hidden, visible, edgeTucked, manualTucked, fullscreenTucked, settingsOpen;
        bool userHiddenAll, hasBeenShown, waylandSurfaceClosed;
        TimerState idle, recovery, settle;
        QString tooltip;
    };
    void loadEditors(bool loadCapture = true);
    void preview();
    void rollback();
    void finish();
    void adoptReplica(FloatingBall *ball);
    bool candidate(QJsonObject *result, bool requireReview, QJsonObject *approvedCapture = nullptr);
    void fail(const QString &message);
    void editBall(const char *key, const QJsonValue &value);
    QJsonObject liveBall(FloatingBall *ball) const;
    void applyBall(FloatingBall *ball, const QJsonObject &values);
    void editDiameter(int value);
    bool hadBeenShown() const {
        for (const auto &original : m_original)
            if (original.visible || original.hasBeenShown) return true;
        return false;
    }
    bool placementUnchanged(const Runtime &original) const {
        for (const auto &output : m_outputs) {
            if (output.screen != original.currentScreen || !output.unchanged()) continue;
            const QSize size = output.geometry.size();
            const qreal scale = qBound(0.6, qMin(size.width() / 1280.0, size.height() / 800.0), 1.0);
            return original.assignedScreen == original.currentScreen
                && original.screenBounds == output.available && original.screenScale == scale
                && output.available.contains(original.geometry)
                && (!original.edgeTucked || output.available.contains(original.expandedGeometry));
        }
        return false;
    }
    void restorePlacement(FloatingBall *ball);
    // A failed full read must leave invalid capture editors repairable, while
    // retaining only schema-owned fields and the global placement defaults.
    static QJsonObject fallbackProfile(QSettings &settings, QJsonObject ball, const QJsonObject &face) {
        for (auto it = ball.begin(); it != ball.end(); ++it) {
            const QString key = QStringLiteral("ball/") + it.key();
            if (!settings.contains(key)) continue;
            const QVariant stored = settings.value(key);
            if (it.key() == QLatin1String("quickFanActions")) it.value() = QJsonArray::fromStringList(stored.toStringList());
            else if (it.value().isBool()) it.value() = stored.toBool();
            else if (it.key() == QLatin1String("ringCount") || it.key() == QLatin1String("dockSide")) it.value() = stored.toInt();
            else it.value() = stored.toDouble();
        }
        ball.insert("diameter", settings.value("ball/diameter", ball.value("statusOrbMode").toBool() ? 60.0 : 56.0).toDouble());
        ball.insert("dockSide", settings.value("ball/dockSide", 1).toInt());
        ball.insert("verticalFraction", settings.value("ball/verticalFraction", .58).toDouble());
        QJsonObject screens;
        settings.beginGroup("screens");
        for (const QString &key : settings.childGroups()) {
            settings.beginGroup(key);
            bool owned = false;
            for (const char *field : {"dockSide", "verticalFraction", "diameter", "hidden"})
                owned = owned || settings.contains(QLatin1String(field));
            if (owned) screens.insert(key, QJsonObject{
                {"dockSide", settings.value("dockSide", ball.value("dockSide").toInt()).toInt()},
                {"verticalFraction", settings.value("verticalFraction", ball.value("verticalFraction").toDouble()).toDouble()},
                {"diameter", settings.value("diameter", ball.value("diameter").toDouble()).toDouble()},
                {"hidden", settings.value("hidden", false).toBool()}});
            settings.endGroup();
        }
        settings.endGroup();
        const auto macroBytes = settings.value("quickDeck/macros", "[]").toString().toUtf8();
        const auto macros = QJsonDocument::fromJson(macroBytes);
        return {{"schemaVersion", 1}, {"ball", ball}, {"orbFace", face}, {"screens", screens},
                {"appearance", QJsonObject{
                    {"panelTintOpacity", settings.value("appearance/panelTintOpacity", Profile::defaultPanelTintOpacity).toDouble()},
                    {"panelBlurEnabled", settings.value("appearance/panelBlurEnabled", Profile::defaultPanelBlurEnabled).toBool()}}},
                {"capture", QJsonObject{}}, {"motion", settings.value("accessibility/motion", "system").toString()},
                {"quickDeckMacros", macroBytes.size() <= Profile::maxBytes && macros.isArray() && ProfileJson::uniqueKeys(macroBytes)
                    ? QJsonValue(macros.array()) : QJsonValue()}};
    }

    QPointer<FloatingBall> m_ball;
    QPointer<QDialog> m_dialog;
    Editors m_editors;
    QPointer<OrbFaceStudio> m_studio;
    QJsonObject m_draft;
    QList<Runtime> m_original;
    QList<Output> m_outputs;
    QList<QPointer<FloatingBall>> m_newReplicas;
    bool m_imported = false;
    bool m_committed = false;
    bool m_loading = false;
    bool m_finished = false;
};
