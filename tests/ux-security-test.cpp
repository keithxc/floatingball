// Benign regression assertions only. Run with QT_QPA_PLATFORM=offscreen.
#include "applauncher.h"
#include "clipboardbubble.h"
#include "quickdeck.h"
#include "systempopover.h"
#include "systempopover_widgets.h"
#include "touchscroll.h"
#include "uiicons.h"
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QSettings>
#include <QSlider>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <cstdio>
#include <cstdlib>
#include <limits>

class UxSecurityTest {
    static void check(bool ok, const char *label)
    {
        if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
        std::printf("PASS: %s\n", label);
    }
    static void clipboard()
    {
        ClipboardBubble bubble;
        bubble.setRecordingEnabled(false);
        class DeferredMime final : public QMimeData {
        public:
            mutable bool requested = false;
            QStringList formats() const override { return {QStringLiteral("text/plain")}; }
        protected:
            QVariant retrieveData(const QString &, QMetaType) const override
            { requested = true; return QStringLiteral("ordinary deferred text"); }
        };
        auto *deferred = new DeferredMime;
        QApplication::clipboard()->setMimeData(deferred);
        bubble.setRecordingEnabled(true);
        check(!deferred->requested && bubble.itemCount() == 0,
              "automatic history leaves deferred MIME retrieval outside the UI process");
        QApplication::clipboard()->setText(QStringLiteral("local test clipboard"));
        check(bubble.itemCount() == 1 && bubble.m_items.first().text == QStringLiteral("local test clipboard"),
              "ordinary copied text continues to enter history");
        check(bubble.recordText(QStringLiteral("older")), "text admitted");
        auto *list = bubble.m_list;
        list->setCurrentRow(0);
        const quint64 id = list->currentItem()->data(Qt::UserRole + 1).toULongLong();
        check(bubble.recordText(QStringLiteral("newer")), "second text admitted");
        check(list->currentItem() && list->currentItem()->data(Qt::UserRole + 1).toULongLong() == id,
              "new clipboard content preserves the selected identity");
        bubble.removeSelected();
        check(!list->currentItem(), "deletion requires a fresh selection");
        bubble.m_items.clear();
        bubble.refreshList();
        QImage image(1024, 2048, QImage::Format_ARGB32);
        image.fill(Qt::blue); // Ordinary 8 MiB image; implicitly shared across items.
        for (int i = 0; i < 4; ++i)
            check(bubble.admitItem({QString::number(i), image, true}), "pinned image admitted");
        check(bubble.recordText(QStringLiteral("keep this text")), "unpinned text admitted");
        list->setCurrentRow(list->count() - 1);
        const quint64 selectedId = list->currentItem()->data(Qt::UserRole + 1).toULongLong();
        check(!bubble.admitItem({QStringLiteral("extra image"), image, false}), "pinned image budget rejects incoming image");
        check(bubble.itemCount() == 5 && list->count() == 5 &&
              list->currentItem()->data(Qt::UserRole + 1).toULongLong() == selectedId,
              "rejected admission preserves text, visible rows and selection");
        bubble.m_items.clear();
        bubble.refreshList();
        for (int i = 0; i < 50; ++i)
            check(bubble.recordText(QString::number(i), true), "pinned text admitted");
        bubble.m_scratchEdit->setText(QStringLiteral("unsaved draft"));
        bubble.addQuickScratch();
        check(bubble.m_scratchEdit->text() == QStringLiteral("unsaved draft") && bubble.itemCount() == 50,
              "full pinned history preserves rejected scratch draft");
    }
    static void sliders()
    {
        auto *deck = new QuickDeck;
        const auto oldVolume = deck->m_volumeRevision;
        deck->m_volumeSlider->setValue(71);
        deck->acceptVolume(oldVolume, 12, false, true);
        check(deck->m_volumeSlider->value() == 71 && deck->m_pendingVolume == 71,
              "stale volume response cannot replace pending user write");
        deck->m_volumeDebounce->stop();
        deck->acceptVolume(oldVolume, 13, false, true);
        check(deck->m_volumeSlider->value() == 71, "obsolete volume response rejected after debounce");
        const auto oldBrightness = deck->m_brightnessRevision;
        deck->m_brightnessSlider->setValue(81);
        deck->acceptBrightness(oldBrightness, 15, true);
        check(deck->m_pendingBrightness == 81 && deck->m_brightnessSlider->value() == 81,
              "stale brightness response cannot replace pending user write");
        deck->m_brightnessDebounce->stop();
        QPointer<QuickDeck> guard(deck);
        QObject::connect(deck, &QuickDeck::brightnessStateChanged, qApp, [deck] { delete deck; });
        deck->acceptBrightness(deck->m_brightnessRevision, 66, true);
        check(!guard, "brightness query emission permits synchronous deck deletion");
        deck = new QuickDeck;
        guard = deck;
        QObject::connect(deck, &QuickDeck::audioStateChanged, qApp, [deck] { delete deck; });
        deck->m_volumeSlider->setValue(72);
        check(!guard, "volume edit emission permits synchronous deck deletion");
        deck = new QuickDeck;
        guard = deck;
        QObject::connect(deck, &QuickDeck::brightnessStateChanged, qApp, [deck] { delete deck; });
        deck->m_brightnessSlider->setValue(82);
        check(!guard, "brightness edit emission permits synchronous deck deletion");
        // No timer is processed, no query or system setter is invoked in this test.
    }
    static void scrolling()
    {
        QScrollArea outer;
        auto *content = new QWidget;
        auto *inner = new QScrollArea(content);
        outer.setWidget(content);
        auto *innerController = TouchScrollController::install(inner);
        auto *collision = new QWidget(&outer);
        collision->setObjectName(QStringLiteral("floatingballTouchScroll"));
        auto *controller = TouchScrollController::install(&outer);
        check(controller != innerController && controller->parent() == &outer,
              "nested and same-named widgets do not alias scroll controllers");
        check(TouchScrollController::install(&outer) == controller, "installation reuses direct typed controller");
        auto *bar = outer.verticalScrollBar();
        bar->setRange(0, std::numeric_limits<int>::max());
        bar->setValue(std::numeric_limits<int>::max() - 1);
        controller->startMomentum(3.2);
        check(controller->m_momentumAnim->endValue().toInt() == std::numeric_limits<int>::max(),
              "momentum clamps in wide arithmetic");
        controller->stopMomentum();
        bar->setValue(400);
        int changes = 0;
        QObject::connect(controller->m_momentumAnim, &QVariantAnimation::valueChanged,
                         &outer, [&changes] { ++changes; });
        controller->startMomentum(-1.0);
        // start() may deliver one initial value; configuration must deliver none.
        check(changes <= 1, "reused animation setup does not publish intermediate values");
        controller->stopMomentum();
        int swipes = 0;
        controller->onHorizontalSwipe = [&swipes](int) { ++swipes; };
        auto swipe = [&] {
            QWheelEvent event(QPointF(5, 5), QPointF(5, 5), QPoint(-60, 0), QPoint(),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(outer.viewport(), &event);
        };
        swipe();
        // Simulate an idle boundary without sleeping or processing queued work.
        controller->m_wheelIdle.invalidate();
        swipe();
        check(swipes == 2, "phase-less horizontal gestures reset across idle boundaries");
    }
    static void lifetimes()
    {
        auto *model = new AppDockModel;
        auto *launcher = new AppLauncherPopover(model);
        DockAppEntry entry;
        entry.name = QStringLiteral("Benign test app");
        launcher->showTileContextMenu(entry, QPoint(20, 20));
        QPointer<QMenu> menu = launcher->findChild<QMenu *>();
        check(menu && menu->parent() == launcher, "launcher uses heap-owned nonblocking menu");
        delete model;
        check(!launcher->m_dockModel && !launcher->m_liveRefreshTimer->isActive(),
              "model destruction clears guard and stops launcher refresh");
        delete launcher;
        check(!menu, "launcher teardown safely owns menu teardown");
        auto *monitor = new SystemStatusMonitor;
        SystemPopover popover(monitor);
        delete monitor;
        check(!popover.m_monitor && !popover.isEnabled(), "popover guards independent monitor teardown");
    }
    static void iconAndWheel()
    {
        check(FloatingIcons::make(FloatingIcons::Orb, Qt::white, 0).isNull(), "zero icon size rejected");
        check(FloatingIcons::make(FloatingIcons::Orb, Qt::white, std::numeric_limits<int>::max()).isNull(),
              "oversized icon rejected before multiplication");
        for (int icon = FloatingIcons::Orb; icon <= FloatingIcons::Cellular; ++icon)
            check(!FloatingIcons::make(static_cast<FloatingIcons::Icon>(icon), Qt::white, 24).isNull(),
                  "split renderer preserves supported icons");
        CapsuleSlider slider(FloatingIcons::Volume, Qt::blue, Qt::gray);
        slider.setValue(50);
        int edits = 0;
        slider.onValueChanged = [&edits](int) { ++edits; };
        QWheelEvent event(QPointF(5, 5), QPointF(5, 5), QPoint(24, 0), QPoint(120, 0),
                          Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        QApplication::sendEvent(&slider, &event);
        check(slider.value() == 50 && edits == 0, "horizontal wheel does not write volume or brightness");
    }
public:
    static void run() { clipboard(); sliders(); scrolling(); lifetimes(); iconAndWheel(); }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    if (argc != 2) return 2;
    const QString scratch = QString::fromLocal8Bit(argv[1]);
    if (!QDir::isAbsolutePath(scratch) || !QDir().mkpath(scratch)) return 2;
    QTemporaryDir settings(QDir(scratch).filePath(QStringLiteral("ux-security-XXXXXX")));
    if (!settings.isValid()) return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings initial(QSettings::IniFormat, QSettings::UserScope, "FloatingBall", "FloatingBall");
    initial.setValue("dock/initialized", true);
    initial.setValue("clipboard/enabled", false);
    UxSecurityTest::run();
    return 0;
}
