#include "desktopactions.h"
#include "display_brightness.h"
#include "quickdeck.h"
#include "systempopover.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QLabel>
#include <QMetaObject>
#include <QMouseEvent>
#include <QSettings>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVariant>
#include <cmath>
#include <cstdio>
#include <stdexcept>

// Standalone integration coverage: no QtTest, private access, native display
// backend, or replacement widget callbacks. The owner supplies a resolved
// MYGIT tests directory as argv[1]; every settings file lives beneath it.
namespace {
int checks = 0;

void check(bool condition, const char *message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void near(int actual, int expected, const char *message, int tolerance = 1)
{
    if (std::abs(actual - expected) > tolerance)
        std::fprintf(stderr, "  actual=%d expected=%d tolerance=%d\n", actual, expected, tolerance);
    check(std::abs(actual - expected) <= tolerance, message);
}

void settle(int milliseconds = 0)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void mouse(QWidget *widget, QEvent::Type type, QPointF position)
{
    const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const auto buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    const QPointF global = QPointF(widget->mapToGlobal(QPoint())) + position;
    QMouseEvent event(type, position, global, button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(widget, &event);
}

void click(QWidget *widget, QPointF position)
{
    mouse(widget, QEvent::MouseButtonPress, position);
    mouse(widget, QEvent::MouseButtonRelease, position);
}

void key(QWidget *widget, int code)
{
    QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier);
    QCoreApplication::sendEvent(widget, &press);
    QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier);
    QCoreApplication::sendEvent(widget, &release);
}

template<class T> T *named(QWidget &parent, const char *name)
{
    // CapsuleSlider deliberately has no Q_OBJECT. A QWidget lookup followed by
    // a C++ cast checks its real type without inheriting QWidget's metaobject.
    auto *widget = parent.findChild<QWidget *>(QLatin1String(name));
    auto *result = dynamic_cast<T *>(widget);
    if (!result) std::fprintf(stderr, "  missing/wrong widget: %s\n", name);
    check(result != nullptr, "required real widget exists with the expected C++ type");
    return result;
}

const QString primaryId = QStringLiteral("fixture:primary/0");
const QString secondaryId = QStringLiteral("fixture:secondary/1");
const QString readOnlyId = QStringLiteral("fixture:readonly/2");

QList<DisplayBrightnessInfo> displays(int count)
{
    const QList<DisplayBrightnessInfo> all{
        {primaryId, QStringLiteral("Fixture primary"), true, true, 30, true, QStringLiteral("memory")},
        {secondaryId, QStringLiteral("Fixture secondary"), false, false, 60, true, QStringLiteral("memory")},
        {readOnlyId, QStringLiteral("Fixture read only"), false, false, 40, false, QStringLiteral("memory")}
    };
    return all.mid(0, count);
}

class MemoryDisplays final : public DisplayBrightnessBackend
{
public:
    struct Write { QString id; int percent; };
    explicit MemoryDisplays(int count) : rows(displays(count))
    {
        DesktopActions::setDisplayBrightnessBackendForTesting(this);
    }
    ~MemoryDisplays() override
    {
        DesktopActions::setDisplayBrightnessBackendForTesting(nullptr);
    }
    void query(std::function<void(QList<DisplayBrightnessInfo>)> callback) override
    {
        ++queries;
        callback(rows);
    }
    void set(const QString &id, int percent) override
    {
        for (auto &row : rows) {
            if (row.id != id || !row.controllable) continue;
            writes.append({id, percent});
            row.percent = percent;
            return;
        }
        ++invalidWrites;
    }
    int percent(const QString &id) const
    {
        for (const auto &row : rows) if (row.id == id) return row.percent;
        return -1;
    }
    int writeCount(const QString &id) const
    {
        int count = 0;
        for (const auto &write : writes) if (write.id == id) ++count;
        return count;
    }
    QList<DisplayBrightnessInfo> rows;
    QList<Write> writes;
    int queries = 0;
    int invalidWrites = 0;
};

struct Audio { int percent = -1; bool muted = false; bool supported = false; };

Audio audio()
{
    Audio result;
    bool called = false;
    DesktopActions::queryVolume([&](int percent, bool muted, bool supported) {
        result = {percent, muted, supported};
        called = true;
    });
    check(called && result.supported, "offscreen audio query uses the synchronous local fake");
    return result;
}

class CaseSettings
{
public:
    explicit CaseSettings(const QString &root)
        : directory(QDir(root).filePath(QStringLiteral("case-XXXXXX")))
    {
        check(directory.isValid(), "case settings directory is isolated under argv[1]");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.path());
        DesktopActions::setVolume(30);
        if (audio().muted) {
            bool called = false;
            DesktopActions::toggleMute([&](int, bool muted, bool supported) {
                called = supported && !muted;
            });
            check(called, "each case starts with unmuted fake audio");
        }
        near(audio().percent, 30, "each case starts at fake volume 30", 0);
    }
private:
    QTemporaryDir directory;
};

struct Signals {
    QList<int> brightness;
    QList<Audio> volume;
    void watch(SystemPopover &popover)
    {
        QObject::connect(&popover, &SystemPopover::brightnessStateChanged, &popover,
                         [this](int percent) { brightness.append(percent); });
        QObject::connect(&popover, &SystemPopover::audioStateChanged, &popover,
                         [this](int percent, bool muted) { volume.append({percent, muted, true}); });
    }
    void watch(QuickDeck &deck)
    {
        QObject::connect(&deck, &QuickDeck::brightnessStateChanged, &deck,
                         [this](int percent) { brightness.append(percent); });
        QObject::connect(&deck, &QuickDeck::audioStateChanged, &deck,
                         [this](int percent, bool muted) { volume.append({percent, muted, true}); });
    }
    void clear() { brightness.clear(); volume.clear(); }
};

void home(SystemPopover &popover)
{
    popover.setAutoDismissEnabled(false);
    popover.showPage(SystemPopover::PageHome);
    popover.show();
    popover.refreshCurrentPage();
    settle();
}

QPointF atPercent(const CapsuleSlider &slider, int percent)
{
    // Public visual contract: a 10px inset at each end of the vertical track.
    const qreal fraction = qreal(percent - slider.minimum()) / (slider.maximum() - slider.minimum());
    return {slider.width() / 2.0, 10.0 + (1.0 - fraction) * (slider.height() - 20.0)};
}

QPointF icon(const CapsuleSlider &slider)
{
    return {slider.width() / 2.0, slider.height() - 22.0};
}

void homeGesture(const QString &root, bool brightness)
{
    CaseSettings settings(root);
    MemoryDisplays backend(2);
    Signals events;
    SystemStatusMonitor monitor; // Never enabled: no platform watchers or polling.
    SystemPopover popover(&monitor);
    events.watch(popover);
    home(popover);
    auto *slider = named<CapsuleSlider>(popover, brightness ? "homeBrightnessSlider" : "homeVolumeSlider");
    check(slider->isVisible() && slider->isEnabled(), "Home capsule is visible and interactive");
    near(slider->value(), 30, "Home refresh obtains initial 30 from the fake", 0);
    events.clear();
    backend.writes.clear();
    const auto noChanges = [&] { return events.brightness.isEmpty() && events.volume.isEmpty(); };
    const QPointF press = atPercent(*slider, 90);
    mouse(slider, QEvent::MouseButtonPress, press);
    near(slider->value(), 30, "press near 90 does not jump from 30", 0);
    mouse(slider, QEvent::MouseMove, press - QPointF(0, 4.99));
    near(slider->value(), 30, "movement below 5.0 logical pixels leaves the value unchanged", 0);
    settle(140);
    check(noChanges() && backend.writes.isEmpty(), "subthreshold press emits no callbacks or delayed writes");
    near(audio().percent, 30, "subthreshold Home interaction leaves fake audio unchanged", 0);

    const QPointF anchor = press - QPointF(0, 5.0);
    mouse(slider, QEvent::MouseMove, anchor);
    near(slider->value(), 30, "crossing at exactly 5px anchors without a jump", 0);
    check(noChanges(), "threshold crossing emits no value callback");
    const qreal span = slider->height() - 20.0;
    mouse(slider, QEvent::MouseMove, anchor - QPointF(0, span * .10));
    near(slider->value(), 40, "relative upward drag adds 10 percent to the original value");
    if (brightness) {
        check(events.brightness.size() == 1, "relative brightness drag emits one callback");
        near(events.brightness.last(), 40, "Home brightness signal follows relative drag");
    } else {
        check(events.volume.size() == 1, "relative volume drag emits one callback");
        near(events.volume.last().percent, 40, "Home audio signal follows relative drag");
    }
    const QPointF end = anchor + QPointF(0, span * .20);
    mouse(slider, QEvent::MouseMove, end);
    near(slider->value(), 10, "relative downward drag subtracts 20 percent from the original value");
    mouse(slider, QEvent::MouseButtonRelease, end);
    settle(180);
    if (brightness) {
        check(backend.writeCount(primaryId) == 1 && backend.writes.size() == 1,
              "Home drag coalesces to one primary-key brightness write");
        near(backend.percent(primaryId), 10, "Home drag writes the final brightness");
        near(monitor.snapshot().brightnessPercent, 10, "primary drag updates the orb snapshot");
        check(events.volume.isEmpty(), "brightness drag does not emit audio signals");
    } else {
        near(audio().percent, 10, "Home drag writes the final fake volume");
        check(backend.writes.isEmpty() && events.brightness.isEmpty(), "volume drag does not write or signal brightness");
    }

    events.clear();
    backend.writes.clear();
    const QPointF tap = atPercent(*slider, 80);
    mouse(slider, QEvent::MouseButtonPress, tap);
    mouse(slider, QEvent::MouseMove, tap + QPointF(0, .1));
    near(slider->value(), 10, "a short tap keeps its previous value until release");
    check(noChanges(), "short tap has no press/move callback");
    mouse(slider, QEvent::MouseButtonRelease, tap + QPointF(0, .1));
    near(slider->value(), 80, "subthreshold tap jumps to 80 only on release");
    if (brightness) {
        check(events.brightness.size() == 1 && events.volume.isEmpty(), "brightness tap emits only one brightness callback");
        near(events.brightness.last(), 80, "brightness tap signal carries the release value");
    } else {
        check(events.volume.size() == 1 && events.brightness.isEmpty(), "volume tap emits only one audio callback");
        near(events.volume.last().percent, 80, "volume tap signal carries the release value");
    }
    check(popover.currentPage() == SystemPopover::PageHome, "track tap does not activate the brightness icon");
    settle(180);
    if (brightness) {
        check(backend.writes.size() == 1 && backend.writeCount(primaryId) == 1,
              "brightness tap writes only the primary display");
        near(backend.percent(primaryId), 80, "brightness tap commits 80");
    } else {
        near(audio().percent, 80, "volume tap commits 80");
        check(!audio().muted, "volume track tap does not mute");
    }

    // A thumb near the bottom overlaps the icon hit zone. Once dragged it must
    // remain a slider gesture, rather than toggling mute or opening PageDisplay.
    backend.rows[0].percent = 10;
    DesktopActions::setVolume(10);
    popover.refreshCurrentPage();
    events.clear();
    backend.writes.clear();
    near(slider->value(), 10, "refresh reseeds the thumb near the icon", 0);
    const QPointF thumb = atPercent(*slider, 10);
    check(thumb.y() >= slider->height() - 44.0, "low thumb lies inside the icon action region");
    mouse(slider, QEvent::MouseButtonPress, thumb);
    mouse(slider, QEvent::MouseMove, thumb - QPointF(0, 5));
    near(slider->value(), 10, "dragging a low thumb anchors without invoking its icon", 0);
    const QPointF thumbEnd = thumb - QPointF(0, 5 + span * .10);
    mouse(slider, QEvent::MouseMove, thumbEnd);
    mouse(slider, QEvent::MouseButtonRelease, thumbEnd);
    near(slider->value(), 20, "thumb drag through the icon region adjusts relatively");
    check(popover.currentPage() == SystemPopover::PageHome && !audio().muted,
          "thumb drag does not activate either icon action");
    settle(180);
    check(backend.invalidWrites == 0, "Home gestures never address unsupported or unknown displays");
}

QList<CapsuleSlider *> capsules(QWidget &parent)
{
    QList<CapsuleSlider *> result;
    for (auto *widget : parent.findChildren<QWidget *>())
        if (auto *slider = dynamic_cast<CapsuleSlider *>(widget)) result.append(slider);
    return result;
}

CapsuleSlider *displayCapsule(QWidget &page, const QString &id)
{
    CapsuleSlider *result = nullptr;
    for (auto *slider : capsules(page)) {
        if (slider->property("displayId").toString() != id) continue;
        check(result == nullptr, "a display ID identifies only one page capsule");
        result = slider;
    }
    check(result != nullptr, "supported display has a real capsule addressed by displayId");
    return result;
}

void fixtureMatrix(const QString &root, int count)
{
    CaseSettings settings(root);
    MemoryDisplays backend(count);
    Signals events;
    SystemStatusMonitor monitor;
    SystemPopover popover(&monitor);
    events.watch(popover);
    home(popover);
    auto *brightness = named<CapsuleSlider>(popover, "homeBrightnessSlider");
    auto *volume = named<CapsuleSlider>(popover, "homeVolumeSlider");
    auto *entry = named<QToolButton>(popover, "homeDisplaysEntry");
    check(brightness->isVisible() == (count > 0), "Home brightness is absent only for the zero-display fixture");
    check(entry->isVisible() == (count >= 2), "Home subpage affordance appears only for multiple displays");
    check(bool(brightness->onIconTapped) == (count >= 2), "single-display Home has no icon navigation action");
    check(volume->isVisible() && volume->isEnabled(), "Home volume remains available for every display topology");
    near(volume->value(), 30, "Home refresh reads fake volume for every topology", 0);
    if (count > 0) {
        near(brightness->value(), 30, "Home represents the primary display", 0);
        check(brightness->property("displayId").toString() == primaryId, "Home capsule exposes the primary displayId");
        check(monitor.snapshot().brightnessAvailable, "supported primary supplies orb brightness");
        near(monitor.snapshot().brightnessPercent, 30, "orb starts at the primary brightness", 0);
    } else {
        check(!monitor.snapshot().brightnessAvailable, "zero displays leaves orb brightness unavailable");
    }

    if (count == 1) {
        events.clear();
        // With no subpage action, the bottom region is ordinary brightness track.
        click(brightness, icon(*brightness));
        check(popover.currentPage() == SystemPopover::PageHome, "single-display icon region cannot navigate");
        settle(180);
        check(backend.writeCount(primaryId) == 1, "single-display capsule remains an operative brightness control");
        backend.writes.clear();
    }

    Signals deckEvents;
    QuickDeck deck;
    deckEvents.watch(deck);
    deck.reveal(QPoint(120, 220), false);
    settle();
    auto *selector = named<QComboBox>(deck, "deckDisplaySelector");
    auto *deckBrightness = named<QSlider>(deck, "deckBrightnessSlider");
    auto *deckVolume = named<QSlider>(deck, "deckVolumeSlider");
    check(selector->count() == count, "QuickDeck lists the actual fixture topology including unsupported entries");
    check(selector->isVisible() == (count >= 2), "QuickDeck shows its real selector only for multiple displays");
    check(deckBrightness->isVisible() == (count > 0), "QuickDeck brightness is absent for an empty topology");
    check(deckVolume->isVisible() && deckVolume->isEnabled(), "QuickDeck volume is independent of display support");
    near(deckVolume->value(), 30, "QuickDeck reveal reads synchronous fake audio", 0);
    if (count > 0) {
        check(selector->currentData().toString() == primaryId, "QuickDeck initially selects the primary ID");
        check(deckBrightness->isEnabled(), "QuickDeck primary item is controllable");
        near(deckBrightness->value(), backend.percent(primaryId), "QuickDeck reveal reads primary brightness", 0);
    }
    check(backend.invalidWrites == 0 && backend.writes.isEmpty(), "view refresh/reveal does not write brightness");
    check(backend.queries > 0, "real views query the injected in-memory display backend");
}

void homeIconsAndCards(const QString &root)
{
    CaseSettings settings(root);
    MemoryDisplays backend(3);
    Signals events;
    SystemStatusMonitor monitor;
    SystemPopover popover(&monitor);
    events.watch(popover);
    home(popover);
    auto *volume = named<CapsuleSlider>(popover, "homeVolumeSlider");
    auto *brightness = named<CapsuleSlider>(popover, "homeBrightnessSlider");
    events.clear();

    click(volume, icon(*volume));
    const auto muted = audio();
    check(muted.muted && muted.percent == 30, "separate Home volume icon toggles fake mute without changing volume");
    check(events.volume.size() == 1 && events.volume.last().muted && events.volume.last().percent == 30,
          "Home mute emits the real audio state signal");
    check(events.brightness.isEmpty() && backend.writes.isEmpty(), "Home mute does not affect display brightness");
    check(popover.currentPage() == SystemPopover::PageHome, "Home volume icon cannot open the display page");
    click(volume, icon(*volume));
    check(!audio().muted && volume->value() == 30, "second Home icon click unmutes and preserves the thumb");

    events.clear();
    click(brightness, icon(*brightness));
    check(popover.currentPage() == SystemPopover::PageDisplay, "Home brightness icon opens the public display page");
    settle();
    auto *page = named<QWidget>(popover, "displayPage");
    check(page->isVisible(), "display page is a real visible widget");
    check(events.brightness.isEmpty() && backend.writes.isEmpty(), "brightness icon navigation does not change the value");
    const auto cards = page->findChildren<QWidget *>(QStringLiteral("displayBrightnessCard"));
    check(cards.size() == 3, "three-display page keeps all three display cards");
    check(capsules(*page).size() == 2, "only the two supported cards expose interactive capsules");
    auto *primary = displayCapsule(*page, primaryId);
    auto *secondary = displayCapsule(*page, secondaryId);
    check(primary->isVisible() && secondary->isVisible() && primary->isEnabled() && secondary->isEnabled(),
          "both supported page capsules are visible and selectable");
    near(primary->value(), 30, "primary page capsule has its own initial value", 0);
    near(secondary->value(), 60, "secondary page capsule has its own initial value", 0);

    QWidget *readOnly = nullptr;
    for (auto *card : cards) {
        const auto id = card->property("displayId").toString();
        check(id == primaryId || id == secondaryId || id == readOnlyId, "display cards preserve opaque backend IDs");
        if (id == readOnlyId) readOnly = card;
    }
    check(readOnly != nullptr && readOnly->isVisible(), "unsupported third display remains a visible card");
    check(capsules(*readOnly).isEmpty(), "read-only display exposes no actionable brightness capsule");
    bool hasReadOnlyStatus = false;
    for (auto *label : readOnly->findChildren<QLabel *>(QStringLiteral("rowSub")))
        hasReadOnlyStatus |= label->isVisible() && !label->text().isEmpty();
    check(hasReadOnlyStatus, "unsupported card explains its capability with a visible status label");
    click(readOnly, readOnly->rect().center());
    key(readOnly, Qt::Key_Up);
    check(backend.writes.isEmpty() && events.brightness.isEmpty(), "read-only card input cannot mutate a display");

    click(secondary, atPercent(*secondary, 75));
    click(secondary, atPercent(*secondary, 76));
    near(secondary->value(), 76, "secondary capsule follows its own input");
    near(brightness->value(), 30, "secondary edits leave the hidden Home primary unchanged", 0);
    near(monitor.snapshot().brightnessPercent, 30, "secondary edits do not update the orb snapshot", 0);
    check(events.brightness.isEmpty(), "secondary edits emit no primary orb signal");
    click(primary, atPercent(*primary, 45));
    near(primary->value(), 45, "primary capsule follows independent input");
    near(brightness->value(), 45, "primary edit updates the shared Home capsule");
    near(monitor.snapshot().brightnessPercent, 45, "primary edit updates orb brightness");
    check(events.brightness.size() == 1, "only the primary edit emits brightnessStateChanged");
    near(events.brightness.last(), 45, "orb brightness signal carries the primary edit");
    check(backend.writes.isEmpty(), "both per-display writes remain debounced before the event loop runs");

    // Refresh while both timers are pending: old backend values must not undo
    // local edits, and navigation must not retarget or collapse the timers.
    popover.showPage(SystemPopover::PageHome);
    popover.refreshCurrentPage();
    near(brightness->value(), 45, "Home refresh preserves a pending primary edit");
    settle(200);
    check(backend.writes.size() == 2 && backend.writeCount(primaryId) == 1
          && backend.writeCount(secondaryId) == 1, "two independent debounce timers write exactly two display keys");
    near(backend.percent(primaryId), 45, "primary write uses its own latest value");
    near(backend.percent(secondaryId), 76, "secondary writes coalesce independently to their latest value");
    check(backend.writeCount(readOnlyId) == 0 && backend.invalidWrites == 0, "unsupported third display is never written");
    check(events.brightness.size() == 1, "secondary timer and view refresh emit no extra orb brightness changes");
    popover.showPage(SystemPopover::PageDisplay);
    popover.refreshCurrentPage();
    settle();
    near(displayCapsule(*page, primaryId)->value(), 45, "returning to display page restores the written primary value");
    near(displayCapsule(*page, secondaryId)->value(), 76, "returning to display page restores the written secondary value");
}

void choose(QComboBox &selector, const QString &id)
{
    const int index = selector.findData(id);
    check(index >= 0, "real QuickDeck selector contains the requested opaque display ID");
    // Exercise the actual QComboBox input path, without replacing its model or
    // emitting its signal by hand. Unsupported entries are still selectable.
    for (int remaining = selector.count(); selector.currentIndex() != index && remaining > 0; --remaining) {
        const int before = selector.currentIndex();
        key(&selector, before < index ? Qt::Key_Down : Qt::Key_Up);
        check(selector.currentIndex() != before, "selector keyboard input changes the actual selected item");
    }
    check(selector.currentData().toString() == id, "selector selection retains the backend display ID");
}

struct DeckTrack {
    qreal start;
    qreal span;
    qreal direction;
    qreal y;
    QPointF at(int percent) const
    {
        return {start + span * (direction > 0 ? percent : 100 - percent) / 100.0, y};
    }
};

DeckTrack deckTrack(const QSlider &slider)
{
    check(slider.orientation() == Qt::Horizontal && slider.minimum() == 0 && slider.maximum() == 100,
          "actual deck slider has the horizontal percentage range");
    QStyleOptionSlider option;
    option.initFrom(&slider);
    option.orientation = slider.orientation();
    option.state |= QStyle::State_Horizontal;
    option.minimum = slider.minimum();
    option.maximum = slider.maximum();
    option.sliderPosition = slider.sliderPosition();
    option.sliderValue = slider.value();
    option.singleStep = slider.singleStep();
    option.pageStep = slider.pageStep();
    option.tickPosition = slider.tickPosition();
    option.tickInterval = slider.tickInterval();
    option.upsideDown = slider.invertedAppearance() != (slider.layoutDirection() == Qt::RightToLeft);
    option.direction = Qt::LeftToRight; // QSlider folds layout direction into upsideDown.
    const auto *style = slider.style();
    const QRect groove = style->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, &slider);
    const QRect handle = style->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, &slider);
    check(handle.width() > 0 && groove.width() > handle.width(), "style supplies a nonempty handle travel");
    return {qreal(groove.left() + handle.width() / 2), qreal(groove.width() - handle.width()),
            option.upsideDown ? -1.0 : 1.0, slider.height() / 2.0};
}

void drainDeckWrites(QuickDeck &deck, int expected)
{
    // Submit the real pending callbacks without sleeping or leaving a timer
    // armed to submit twice. These are direct-child production debounce timers.
    int drained = 0;
    for (auto *timer : deck.findChildren<QTimer *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (!timer->isActive()) continue;
        check(timer->isSingleShot() && (timer->interval() == 75 || timer->interval() == 90),
              "only known deck write debounces are drained");
        timer->stop();
        check(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection),
              "real deck debounce callback can be submitted synchronously");
        ++drained;
    }
    check(drained == expected, "exactly the expected independent deck writes were pending");
}

void quickDeckGestures(const QString &root)
{
    CaseSettings settings(root);
    MemoryDisplays backend(2);
    Signals events;
    QuickDeck deck;
    events.watch(deck);
    deck.reveal(QPoint(120, 220), false);
    settle();
    auto *brightness = named<QSlider>(deck, "deckBrightnessSlider");
    auto *volume = named<QSlider>(deck, "deckVolumeSlider");
    check(named<QComboBox>(deck, "deckDisplaySelector")->currentData().toString() == primaryId,
          "deck gesture fixture targets the primary display");
    for (auto *slider : {brightness, volume}) {
        check(slider->isVisible() && slider->isEnabled(), "real deck gesture control is interactive");
        near(slider->value(), 30, "deck gesture starts at fake value 30", 0);
        events.clear();
        const auto track = deckTrack(*slider);
        const QPointF press = track.at(90);
        mouse(slider, QEvent::MouseButtonPress, press);
        near(slider->value(), 30, "deck press near 90 does not jump from 30", 0);
        check(events.brightness.isEmpty() && events.volume.isEmpty(), "deck press invokes no value callback");
        mouse(slider, QEvent::MouseMove, press - QPointF(track.direction * 4.99, 0));
        near(slider->value(), 30, "deck movement below 5px preserves the value", 0);
        const QPointF anchor = press - QPointF(track.direction * 5, 0);
        mouse(slider, QEvent::MouseMove, anchor);
        near(slider->value(), 30, "deck 5px crossover anchors without a jump", 0);
        check(events.brightness.isEmpty() && events.volume.isEmpty(), "deck threshold crossing invokes no value callback");
        mouse(slider, QEvent::MouseMove, anchor + QPointF(track.direction * track.span * .10, 0));
        near(slider->value(), 40, "real deck relative +10 percent produces 40", 0);
        if (slider == brightness)
            check(events.brightness == QList<int>({40}) && events.volume.isEmpty(), "deck drag invokes its real brightness callback");
        else
            check(events.volume.size() == 1 && events.volume.last().percent == 40 && events.brightness.isEmpty(),
                  "deck drag invokes its real audio callback");
        const QPointF end = anchor - QPointF(track.direction * track.span * .20, 0);
        mouse(slider, QEvent::MouseMove, end);
        near(slider->value(), 10, "real deck relative -20 percent produces 10", 0);
        mouse(slider, QEvent::MouseButtonRelease, end);
        if (slider == brightness)
            check(events.brightness == QList<int>({40, 10}) && events.volume.isEmpty(), "deck brightness release adds no extra callback");
        else
            check(events.volume.size() == 2 && events.volume.last().percent == 10 && !events.volume.last().muted
                  && events.brightness.isEmpty(), "deck audio release adds no extra callback or mute");
    }
    check(backend.writes.isEmpty() && audio().percent == 30, "both deck gesture writes remain debounced");
    drainDeckWrites(deck, 2);
    check(backend.writes.size() == 1 && backend.writeCount(primaryId) == 1 && backend.percent(primaryId) == 10
          && backend.percent(secondaryId) == 60 && audio().percent == 10, "relative deck gestures submit independent fake actions");

    // Reseed through the backend/reveal path, keeping the production callbacks.
    backend.rows[0].percent = 30;
    DesktopActions::setVolume(30);
    deck.hide();
    deck.reveal(QPoint(120, 220), false);
    backend.writes.clear();
    for (auto *slider : {brightness, volume}) {
        near(slider->value(), 30, "fresh reveal restores the deck gesture baseline", 0);
        events.clear();
        const QPointF tap = deckTrack(*slider).at(80);
        mouse(slider, QEvent::MouseButtonPress, tap);
        mouse(slider, QEvent::MouseMove, tap + QPointF(.1, 0));
        near(slider->value(), 30, "deck subthreshold 80-percent tap waits for release", 0);
        check(events.brightness.isEmpty() && events.volume.isEmpty(), "deck tap press and jitter invoke no callback");
        mouse(slider, QEvent::MouseButtonRelease, tap);
        near(slider->value(), 80, "deck subthreshold tap changes to 80 only at release", 0);
        if (slider == brightness)
            check(events.brightness == QList<int>({80}) && events.volume.isEmpty(), "deck tap invokes only the real brightness callback");
        else
            check(events.volume.size() == 1 && events.volume.last().percent == 80 && !events.volume.last().muted
                  && events.brightness.isEmpty(), "deck tap invokes only the real audio callback");
    }
    check(backend.writes.isEmpty() && backend.percent(primaryId) == 30 && audio().percent == 30,
          "release callbacks precede both independent fake actions");
    settle(180); // One real timer drain establishes independent brightness/audio writes.
    check(backend.writes.size() == 1 && backend.writeCount(primaryId) == 1 && backend.percent(primaryId) == 80
          && backend.percent(secondaryId) == 60 && backend.invalidWrites == 0,
          "deck tap debounce writes 80 only to the selected primary display");
    check(audio().percent == 80 && !audio().muted, "deck tap debounce independently writes fake volume 80");
}

void quickDeckWrites(const QString &root)
{
    CaseSettings settings(root);
    MemoryDisplays backend(3);
    Signals events;
    QuickDeck deck;
    events.watch(deck);
    deck.reveal(QPoint(120, 220), false);
    settle();
    auto *selector = named<QComboBox>(deck, "deckDisplaySelector");
    auto *brightness = named<QSlider>(deck, "deckBrightnessSlider");
    auto *volume = named<QSlider>(deck, "deckVolumeSlider");
    auto *mute = named<QToolButton>(deck, "deckMuteBtn");
    check(selector->isVisible() && selector->count() == 3, "QuickDeck uses its actual three-item multi-display selector");
    check(selector->findData(primaryId) >= 0 && selector->findData(secondaryId) >= 0
          && selector->findData(readOnlyId) >= 0, "selector preserves supported and unsupported identities");
    events.clear();

    choose(*selector, secondaryId);
    check(brightness->isEnabled(), "supported secondary selection enables the deck slider");
    near(brightness->value(), 60, "secondary selection displays its independent initial brightness", 0);
    if (auto *status = deck.findChild<QLabel *>(QStringLiteral("deckDisplayStatus")))
        check(!status->isVisible(), "optional deck status is hidden for a supported display");
    key(brightness, Qt::Key_PageUp);
    key(brightness, Qt::Key_Right);
    near(brightness->value(), 71, "real deck slider edits the selected secondary display", 0);
    check(events.brightness.isEmpty(), "secondary deck edits do not emit primary orb brightness");

    choose(*selector, primaryId); // Switch before secondary's debounce fires.
    near(brightness->value(), 30, "switching away from pending secondary edit restores the primary value", 0);
    key(brightness, Qt::Key_PageUp);
    key(brightness, Qt::Key_Right);
    near(brightness->value(), 41, "primary deck slider has an independent pending value", 0);
    check(events.brightness == QList<int>({40, 41}), "only primary deck edits emit the proper brightness values");
    check(backend.writes.isEmpty(), "switching selector items does not prematurely flush either display write");

    choose(*selector, readOnlyId); // Also switch before primary's timeout.
    check(!brightness->isEnabled(), "unsupported selector item disables the brightness control");
    auto *status = named<QLabel>(deck, "deckDisplayStatus");
    check(status->isVisible() && !status->text().isEmpty(),
          "unsupported selector item visibly explains its read-only capability");
    const int readOnlyValue = brightness->value();
    key(brightness, Qt::Key_End);
    click(brightness, brightness->rect().center());
    near(brightness->value(), readOnlyValue, "disabled deck brightness ignores real input", 0);
    check(events.brightness == QList<int>({40, 41}), "selection and read-only input emit no misleading orb signal");
    settle(200);
    check(backend.writes.size() == 2 && backend.writeCount(primaryId) == 1
          && backend.writeCount(secondaryId) == 1, "deck writes survive selector changes with independent display keys");
    near(backend.percent(primaryId), 41, "deck debounce preserves the original primary target", 0);
    near(backend.percent(secondaryId), 71, "deck debounce preserves the original secondary target", 0);
    check(backend.writeCount(readOnlyId) == 0 && backend.invalidWrites == 0, "deck never writes the selected unsupported display");
    near(audio().percent, 30, "deck brightness edits leave fake audio alone", 0);

    // Audio remains functional while an unsupported display is selected.
    events.clear();
    backend.writes.clear();
    key(volume, Qt::Key_PageUp);
    key(volume, Qt::Key_Right);
    near(volume->value(), 41, "actual deckVolumeSlider accepts audio input", 0);
    check(events.volume.size() == 2 && events.volume.last().percent == 41 && !events.volume.last().muted,
          "deck volume emits the proper audio values without muting");
    check(events.brightness.isEmpty(), "deck audio emits no brightness signal");
    settle(180);
    near(audio().percent, 41, "deck volume debounce updates only the local fake audio", 0);
    click(mute, mute->rect().center());
    check(audio().muted && audio().percent == 41, "actual deck mute button toggles fake mute and retains volume");
    check(events.volume.size() == 3 && events.volume.last().muted && events.volume.last().percent == 41,
          "deck mute emits the actual muted audio state");
    check(backend.writes.isEmpty() && events.brightness.isEmpty(), "deck audio cannot write the unsupported display");

    choose(*selector, primaryId);
    near(brightness->value(), 41, "reselecting primary recovers its own committed value", 0);
    choose(*selector, secondaryId);
    near(brightness->value(), 71, "reselecting secondary recovers its own committed value", 0);
    events.clear();
    deck.hide();
    deck.reveal(QPoint(120, 220), false);
    settle();
    check(selector->currentData().toString() == secondaryId, "reveal preserves the selected secondary identity");
    near(brightness->value(), 71, "reveal refreshes the selected display from the fake backend", 0);
    check(events.brightness == QList<int>({41}), "reveal publishes primary brightness even with secondary selected");
    check(events.volume.size() == 1 && events.volume.last().percent == 41 && events.volume.last().muted,
          "reveal refreshes the real deck audio visuals from synchronous fake state");
    check(backend.writes.isEmpty(), "reveal and selection refresh never write backend values");

    // A submitted request is not the hardware's permanent value: a fresh read
    // after debounce must accept quantization/external changes for that ID.
    choose(*selector, primaryId);
    events.clear();
    click(brightness, deckTrack(*brightness).at(80));
    near(brightness->value(), 80, "primary tap requests 80 before hardware rounding", 0);
    check(events.brightness == QList<int>({80}) && backend.writes.isEmpty(), "primary 80 request emits telemetry before debounce");
    drainDeckWrites(deck, 1);
    check(backend.writes.size() == 1 && backend.writes.last().id == primaryId && backend.writes.last().percent == 80,
          "80 request is submitted once to the selected primary ID");
    near(backend.percent(secondaryId), 71, "primary request preserves the secondary target", 0);
    backend.rows[0].percent = 79;
    events.clear();
    deck.hide();
    deck.reveal(QPoint(120, 220), false);
    check(selector->currentData().toString() == primaryId && brightness->property("displayId").toString() == primaryId,
          "post-debounce refresh retains the selected primary identity");
    near(brightness->value(), 79, "fresh reveal accepts actual hardware 79 after requesting 80", 0);
    check(events.brightness == QList<int>({79}), "fresh hardware value replaces optimistic primary telemetry");
    choose(*selector, secondaryId);
    near(brightness->value(), 71, "hardware correction leaves independent secondary brightness intact", 0);
    choose(*selector, primaryId);
    near(brightness->value(), 79, "reselection retains the corrected primary value", 0);
    check(backend.writes.size() == 1 && backend.writeCount(primaryId) == 1 && backend.invalidWrites == 0,
          "hardware correction and reselection never write back or retarget the request");
}

void quickDeckUnsupportedPrimary(const QString &root)
{
    CaseSettings settings(root);
    MemoryDisplays backend(2);
    backend.rows[0].controllable = false;
    Signals events;
    QuickDeck deck;
    events.watch(deck);
    deck.reveal(QPoint(120, 220), false);
    settle();
    auto *selector = named<QComboBox>(deck, "deckDisplaySelector");
    auto *brightness = named<QSlider>(deck, "deckBrightnessSlider");
    check(selector->isVisible() && selector->count() == 2 && selector->currentData().toString() == secondaryId,
          "unsupported primary falls back to the supported secondary selection");
    check(brightness->isEnabled() && brightness->property("displayId").toString() == secondaryId,
          "fallback slider binds the actual supported display ID");
    near(brightness->value(), 60, "fallback selection reads independent secondary brightness", 0);
    check(events.brightness == QList<int>({60}), "fallback representative supplies initial brightness telemetry");
    events.clear();
    key(brightness, Qt::Key_Right);
    check(events.brightness == QList<int>({61}), "supported fallback edit emits representative brightness telemetry");
    drainDeckWrites(deck, 1);
    check(backend.writes.size() == 1 && backend.writeCount(secondaryId) == 1 && backend.percent(secondaryId) == 61,
          "fallback edit writes only the supported secondary display");
    events.clear();
    choose(*selector, primaryId);
    auto *status = named<QLabel>(deck, "deckDisplayStatus");
    check(!brightness->isEnabled() && status->isVisible() && !status->text().isEmpty(),
          "unsupported primary remains selectable with a visible capability explanation");
    const int value = brightness->value();
    key(brightness, Qt::Key_End);
    click(brightness, deckTrack(*brightness).at(80));
    near(brightness->value(), value, "unsupported primary ignores actual slider input", 0);
    check(events.brightness.isEmpty() && events.volume.isEmpty(), "unsupported primary selection/input emits no misleading telemetry");
    deck.hide();
    deck.reveal(QPoint(120, 220), false);
    check(selector->currentData().toString() == primaryId && !brightness->isEnabled() && status->isVisible(),
          "reveal preserves the explicitly selected unsupported primary");
    check(events.brightness == QList<int>({61}), "reveal telemetry follows the supported fallback despite unsupported selection");
    check(backend.writes.size() == 1 && backend.writeCount(primaryId) == 0 && backend.invalidWrites == 0
          && backend.percent(primaryId) == 30 && audio().percent == 30,
          "fallback selection and refresh cannot mutate unsupported brightness or audio");
    drainDeckWrites(deck, 0);
}

} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
    if (argc < 2 || !QDir::isAbsolutePath(QString::fromLocal8Bit(argv[1]))) {
        std::fprintf(stderr, "usage: %s <absolute-resolved-MYGIT-tests-dir>\n", argv[0]);
        return 2;
    }
    const QString root = QString::fromLocal8Bit(argv[1]);
    if (!QDir().mkpath(root)) return 2;
    QTemporaryDir run(QDir(root).filePath(QStringLiteral("display-ui-XXXXXX")));
    if (!run.isValid()) return 2;
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(run.path()));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(run.path()));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, run.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, run.path());
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    try {
        check(QGuiApplication::platformName() == QLatin1String("offscreen"), "offscreen selected before QApplication");
        std::puts("RUN: Home volume gestures");
        homeGesture(run.path(), false);
        std::puts("RUN: Home brightness gestures");
        homeGesture(run.path(), true);
        for (int count = 0; count <= 3; ++count) {
            std::printf("RUN: %d-display fixture\n", count);
            fixtureMatrix(run.path(), count);
        }
        std::puts("RUN: Home icons and independent display cards");
        homeIconsAndCards(run.path());
        std::puts("RUN: QuickDeck selector, keyed writes and audio");
        quickDeckWrites(run.path());
        std::puts("RUN: QuickDeck real slider gestures and fake actions");
        quickDeckGestures(run.path());
        std::puts("RUN: QuickDeck unsupported primary fallback and telemetry");
        quickDeckUnsupportedPrimary(run.path());
        std::printf("PASS: display UI integration (%d checks)\n", checks);
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL after %d checks: %s\n", checks, error.what());
        return 1;
    }
}
