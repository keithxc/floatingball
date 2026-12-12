#include "desktopactions.h"

#include <QGuiApplication>
#include <QTextStream>
#include <QThread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using Displays = QList<DisplayBrightnessInfo>;
using Callback = std::function<void(Displays)>;
int failures = 0;

void check(bool ok, const char *message)
{
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << message << '\n';
        ++failures;
    }
}

DisplayBrightnessInfo display(const char *id, int percent, bool primary = false,
                              bool controllable = true, bool builtIn = false)
{
    return {QString::fromLatin1(id), QStringLiteral("Display %1").arg(QString::fromLatin1(id)),
            primary, builtIn, percent, controllable, QStringLiteral("fake")};
}

class FakeBackend final : public DisplayBrightnessBackend {
public:
    struct Write { QString id; int percent; };
    Displays displays;
    QList<Write> writes;
    std::vector<Callback> pending;
    bool deferred = false;
    int queries = 0;
    int setCalls = 0;

    void query(Callback callback) override
    {
        ++queries;
        if (deferred) pending.push_back(std::move(callback));
        else callback(displays);
    }
    void set(const QString &id, int percent) override
    {
        ++setCalls;
        // Mirror native target validation: current hardware is independent of
        // any returned (possibly delayed) inventory. Never reuse a slot/index.
        DisplayBrightnessInfo *target = nullptr;
        for (auto &entry : displays) {
            if (entry.id != id) continue;
            if (target) return;
            target = &entry;
        }
        if (id.isEmpty() || !target || !target->controllable) return;
        writes.append({id, percent});
        target->percent = percent;
    }
    void reply(size_t index, Displays snapshot)
    {
        if (index >= pending.size() || !pending[index]) {
            check(false, "fake reply index exists");
            return;
        }
        auto callback = std::move(pending[index]);
        callback(std::move(snapshot));
    }
};

class Injection {
public:
    explicit Injection(DisplayBrightnessBackend &backend)
    {
        DesktopActions::setDisplayBrightnessBackendForTesting(&backend);
    }
    ~Injection() { DesktopActions::setDisplayBrightnessBackendForTesting(nullptr); }
};

Displays snapshot()
{
    Displays result;
    bool completed = false;
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        completed = true;
        result = std::move(displays);
    });
    check(completed, "immediate fake query completes synchronously");
    return result;
}

void legacyState(int expected, bool supported)
{
    bool completed = false;
    DesktopActions::queryBrightness([&](int percent, bool available) {
        completed = true;
        check(percent == expected && available == supported, "legacy query selects expected display");
    });
    check(completed, "immediate legacy query completes synchronously");
}

bool wrote(const FakeBackend &fake, qsizetype index, const char *id, int percent)
{
    return index < fake.writes.size() && fake.writes[index].id == QString::fromLatin1(id)
        && fake.writes[index].percent == percent;
}

void audioState(int expectedPercent, bool expectedMuted)
{
    bool completed = false;
    DesktopActions::queryVolume([&](int percent, bool muted, bool supported) {
        completed = true;
        check(percent == expectedPercent && muted == expectedMuted && supported,
              "isolated audio query returns expected supported state");
    });
    check(completed, "isolated audio query completes synchronously");
}

void audioCoreApplicationGuardChecks(int &argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qunsetenv("FLOATINGBALL_TEST_NO_HARDWARE");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    audioState(0, true); // First audio call in this process checks the initial state.
    DesktopActions::setVolume(17);
    audioState(17, false);
    qputenv("QT_QPA_PLATFORM", "minimal");
    DesktopActions::setVolume(0);
    audioState(0, false);
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
    qputenv("QT_QPA_PLATFORM", "unused-platform");
    DesktopActions::toggleMute({});
    audioState(0, true);
    qputenv("QT_QPA_PLATFORM", "offscreen");
}

void audioIsolationChecks()
{
    // The real GUI platform is offscreen; its environment can no longer choose
    // a hardware platform. The core-only checks left the process state at 0/mute.
    const auto platform = QGuiApplication::platformName().toLower();
    const bool isolated = platform == QLatin1String("offscreen") || platform == QLatin1String("minimal");
    check(isolated, "GUI audio checks require an actual offscreen/minimal platform");
    if (!isolated) return;
    qunsetenv("FLOATINGBALL_TEST_NO_HARDWARE");
    qputenv("QT_QPA_PLATFORM", "unused-platform");
    audioState(0, true);
    DesktopActions::queryVolume({});
    DesktopActions::setVolume(-42);
    audioState(0, true);
    DesktopActions::setVolume(142);
    audioState(100, false);
    bool completed = false;
    DesktopActions::toggleMute([&](int percent, bool muted, bool supported) {
        completed = true;
        check(percent == 100 && muted && supported, "isolated toggle changes only mute");
    });
    check(completed, "isolated audio toggle completes synchronously");
    DesktopActions::setVolume(0);
    audioState(0, true);
    DesktopActions::setVolume(35);
    audioState(35, false);
    DesktopActions::toggleMute({});
    audioState(35, true);
    DesktopActions::toggleMute({});
    audioState(35, false);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
}

void deviceCountChecks()
{
    FakeBackend fake;
    Injection injection(fake);
    check(DesktopActions::hasDisplayBrightnessBackendForTesting(), "fake injection is visible");
    check(snapshot().isEmpty(), "zero-device topology is empty");
    legacyState(50, false);
    DesktopActions::setBrightness(80);
    DesktopActions::setDisplayBrightness(QStringLiteral("missing"), 80);
    DesktopActions::setDisplayBrightness(QString(), 80);
    check(fake.writes.isEmpty(), "zero devices and empty IDs cannot write");

    fake.displays = {display("internal", 42, true, true, true)};
    const auto one = snapshot();
    check(one.size() == 1 && one[0].id == QLatin1String("internal")
              && one[0].name == QLatin1String("Display internal") && one[0].isPrimary
              && one[0].isBuiltIn && one[0].percent == 42 && one[0].controllable
              && one[0].backend == QLatin1String("fake"), "one-device metadata is preserved");
    legacyState(42, true);
    DesktopActions::setBrightness(-40);
    DesktopActions::setDisplayBrightness(QStringLiteral("internal"), 140);
    check(fake.writes.size() == 2 && wrote(fake, 0, "internal", 0)
              && wrote(fake, 1, "internal", 100), "both setters clamp writes to [0,100]");
    fake.displays[0].controllable = false;
    legacyState(50, false);
    DesktopActions::setBrightness(22);
    DesktopActions::setDisplayBrightness(QStringLiteral("internal"), 22);
    check(fake.writes.size() == 2, "single read-only display cannot be written");

    fake.writes.clear();
    fake.displays = {display("left", 25), display("right", 75, true)};
    check(snapshot().size() == 2, "two-device topology is preserved");
    legacyState(75, true);
    DesktopActions::setDisplayBrightness(QStringLiteral("left"), 11);
    DesktopActions::setDisplayBrightness(QStringLiteral("right"), 88);
    check(fake.writes.size() == 2 && wrote(fake, 0, "left", 11) && wrote(fake, 1, "right", 88),
          "two independent setters preserve target IDs and values");
    check(fake.displays[0].percent == 11 && fake.displays[1].percent == 88,
          "setting one display does not change the other");
    DesktopActions::setBrightness(61);
    check(wrote(fake, 2, "right", 61), "legacy setter selects primary controllable display");
    fake.displays[1].isPrimary = false;
    legacyState(11, true);
    DesktopActions::setBrightness(36);
    check(wrote(fake, 3, "left", 36), "legacy falls back to first controllable display");

    fake.writes.clear();
    fake.displays = {display("readonly", 99, true, false), display("external", 41),
                     display("internal", 63, false, true, true)};
    check(snapshot().size() == 3, "three-device topology is preserved");
    legacyState(41, true);
    DesktopActions::setBrightness(52);
    DesktopActions::setDisplayBrightness(QStringLiteral("internal"), 72);
    DesktopActions::setDisplayBrightness(QStringLiteral("readonly"), 20);
    check(fake.writes.size() == 2 && wrote(fake, 0, "external", 52)
              && wrote(fake, 1, "internal", 72), "read-only primary is skipped and setters remain independent");
    fake.displays[2].isPrimary = true;
    legacyState(72, true);
    DesktopActions::setBrightness(29);
    check(wrote(fake, 2, "internal", 29), "refreshed primary replaces the previous selection");
    fake.displays.removeAt(2);
    DesktopActions::setDisplayBrightness(QStringLiteral("internal"), 8);
    check(fake.writes.size() == 3, "removed display cannot receive an explicit write");
    fake.displays[1].controllable = false;
    legacyState(50, false);
    DesktopActions::setBrightness(12);
    check(fake.writes.size() == 3, "all-read-only topology safely disables legacy writes");
}

void normalizationChecks()
{
    FakeBackend fake;
    Injection injection(fake);
    fake.displays = {display("low", -1), display("high", 101, true)};
    const auto clamped = snapshot();
    check(clamped.size() == 2 && clamped[0].percent == 0 && clamped[1].percent == 100,
          "backend percentages are clamped");
    legacyState(100, true);
    fake.displays = {display("duplicate", 20), display("duplicate", 40, true), display("", 60)};
    const auto ambiguous = snapshot();
    check(ambiguous.size() == 3 && !ambiguous[0].controllable && !ambiguous[1].controllable
              && !ambiguous[2].controllable, "ambiguous and empty IDs are read-only");
    DesktopActions::setDisplayBrightness(QStringLiteral("duplicate"), 30);
    DesktopActions::setBrightness(30);
    check(fake.writes.isEmpty(), "malformed IDs cannot cause ambiguous mutations");
    const int before = fake.queries;
    DesktopActions::queryDisplaysBrightness({});
    DesktopActions::queryBrightness({});
    check(fake.queries == before, "empty callbacks do not start queries");
}

void cachedDispatchChecks()
{
    FakeBackend fake;
    fake.displays = {display("left", 20), display("right", 70, true),
                     display("readonly", 40, false, false)};
    Injection injection(fake);
    snapshot();
    const int scans = fake.queries;
    for (int i = 0; i < 100; ++i)
        DesktopActions::setDisplayBrightness(i % 2 ? QStringLiteral("right") : QStringLiteral("left"), i);
    check(fake.queries == scans && fake.setCalls == 100 && fake.writes.size() == 100,
          "100 explicit writes after inventory dispatch without any new full scan");
    check(fake.displays[0].percent == 98 && fake.displays[1].percent == 99,
          "cached per-ID writes remain independent");
    for (int i = 0; i < 100; ++i) DesktopActions::setBrightness(i);
    check(fake.queries == scans && fake.setCalls == 200 && wrote(fake, 199, "right", 99),
          "100 legacy writes also reuse the confirmed preferred display");
    DesktopActions::setDisplayBrightness(QStringLiteral("missing"), 42);
    DesktopActions::setDisplayBrightness(QStringLiteral("readonly"), 42);
    DesktopActions::setDisplayBrightness(QString(), 42);
    check(fake.queries == scans && fake.setCalls == 200,
          "unknown, empty and cached read-only IDs are declined before backend dispatch");

    fake.displays[0].isPrimary = true;
    fake.displays[1].isPrimary = false;
    DesktopActions::setBrightness(12);
    check(wrote(fake, 200, "right", 12), "legacy selection uses the last confirmed primary");
    snapshot();
    DesktopActions::setBrightness(34);
    check(fake.queries == scans + 1 && wrote(fake, 201, "left", 34),
          "explicit query refreshes inventory and preferred target");
    fake.deferred = true;
    DesktopActions::queryDisplaysBrightness([](Displays) {});
    DesktopActions::setDisplayBrightness(QStringLiteral("right"), 56);
    check(fake.queries == scans + 2 && wrote(fake, 202, "right", 56),
          "write during refresh dispatches immediately from confirmed inventory");
    fake.reply(0, fake.displays);
}

void staleTargetChecks()
{
    FakeBackend fake;
    fake.displays = {display("removed", 10, true), display("old-identity", 20),
                     display("permission", 30), display("ambiguous", 40), display("healthy", 50)};
    fake.displays[1].name = QStringLiteral("Same connector");
    Injection injection(fake);
    snapshot();
    // Replacement occupies the same position and has the same friendly name,
    // but its stable hardware identity differs from the cached target.
    fake.displays.removeFirst();
    fake.displays[0] = display("replacement-identity", 21);
    fake.displays[0].name = QStringLiteral("Same connector");
    fake.displays[1].controllable = false;
    fake.displays.append(display("ambiguous", 41));
    const auto unchanged = fake.displays;
    for (const auto *id : {"removed", "old-identity", "permission", "ambiguous"})
        DesktopActions::setDisplayBrightness(QString::fromLatin1(id), 99);
    DesktopActions::setBrightness(99);
    check(fake.queries == 1 && fake.setCalls == 5 && fake.writes.isEmpty(),
          "native-style validation rejects removed, replaced, denied and ambiguous cached targets");
    bool intact = fake.displays.size() == unchanged.size();
    for (qsizetype i = 0; i < fake.displays.size(); ++i)
        intact = intact && fake.displays[i].percent == unchanged[i].percent;
    check(intact, "stale cache causes zero removed or wrong hardware mutations");
    DesktopActions::setDisplayBrightness(QStringLiteral("replacement-identity"), 88);
    check(fake.setCalls == 5, "replacement cannot be targeted until explicitly inventoried");
    DesktopActions::setDisplayBrightness(QStringLiteral("healthy"), 61);
    check(fake.writes.size() == 1 && wrote(fake, 0, "healthy", 61),
          "stale unrelated devices do not block a valid cached target");
    snapshot();
    DesktopActions::setDisplayBrightness(QStringLiteral("replacement-identity"), 62);
    check(fake.queries == 2 && fake.writes.size() == 2 && wrote(fake, 1, "replacement-identity", 62),
          "explicit refresh permits the replacement under its own stable ID");
}

void initialWriteChecks()
{
    {
        FakeBackend fake;
        fake.deferred = true;
        fake.displays = {display("left", 20), display("right", 70, true)};
        Injection injection(fake);
        DesktopActions::setDisplayBrightness(QStringLiteral("left"), 10);
        QList<int> order;
        DesktopActions::queryDisplaysBrightness([&](Displays) {
            order.append(1);
            check(fake.writes.isEmpty(), "superseded initial write does not precede query callback");
        });
        DesktopActions::setDisplayBrightness(QStringLiteral("right"), 30);
        DesktopActions::setDisplayBrightness(QStringLiteral("left"), 140);
        DesktopActions::setDisplayBrightness(QStringLiteral("right"), -40);
        DesktopActions::queryDisplaysBrightness([&](Displays) {
            order.append(2);
            check(fake.writes.size() == 2, "initial writes retain their order relative to query callbacks");
        });
        check(fake.queries == 1 && fake.writes.isEmpty(), "initial per-ID writes and queries share one discovery");
        fake.reply(0, fake.displays);
        check(order == QList<int>({1, 2}) && fake.writes.size() == 2
                  && wrote(fake, 0, "left", 100) && wrote(fake, 1, "right", 0),
              "initial per-ID writes coalesce independently, clamp and preserve callback order");
    }
    {
        FakeBackend fake;
        fake.deferred = true;
        fake.displays = {display("primary", 20, true)};
        Injection injection(fake);
        DesktopActions::setBrightness(18);
        DesktopActions::setBrightness(82);
        check(fake.queries == 1 && fake.writes.isEmpty(), "legacy setter alone awaits one initial discovery");
        fake.reply(0, fake.displays);
        check(fake.writes.size() == 1 && wrote(fake, 0, "primary", 82),
              "latest initial legacy intent wins");
    }
    {
        FakeBackend fake;
        fake.deferred = true;
        fake.displays = {display("other", 20), display("primary", 70, true)};
        Injection injection(fake);
        DesktopActions::setDisplayBrightness(QStringLiteral("primary"), 7);
        DesktopActions::setDisplayBrightness(QStringLiteral("other"), 13);
        DesktopActions::setBrightness(73);
        check(fake.queries == 1, "mixed initial setters share discovery");
        fake.reply(0, fake.displays);
        check(fake.writes.size() == 2 && wrote(fake, 0, "other", 13) && wrote(fake, 1, "primary", 73),
              "later legacy intent supersedes only its target, preserving independent writes");
    }
    {
        FakeBackend fake;
        fake.deferred = true;
        fake.displays = {display("primary", 70, true)};
        Injection injection(fake);
        DesktopActions::setBrightness(9);
        DesktopActions::setDisplayBrightness(QStringLiteral("primary"), 79);
        fake.reply(0, fake.displays);
        check(fake.queries == 1 && fake.writes.size() == 1 && wrote(fake, 0, "primary", 79),
              "later explicit intent supersedes an initial legacy intent");
    }
    {
        FakeBackend fake;
        fake.deferred = true;
        Injection injection(fake);
        DesktopActions::setDisplayBrightness(QStringLiteral("missing"), 80);
        DesktopActions::setBrightness(80);
        fake.reply(0, {});
        DesktopActions::setBrightness(90);
        DesktopActions::setDisplayBrightness(QStringLiteral("missing"), 90);
        check(fake.queries == 1 && fake.setCalls == 0,
              "confirmed empty inventory also prevents scans on subsequent writes");
    }
}

void asyncTopologyChecks()
{
    FakeBackend fake;
    fake.deferred = true;
    Injection injection(fake);
    const Displays old = {display("left", 20, true), display("removed", 70)};
    const Displays refreshed = {display("left", 24), display("new", 62, true)};
    fake.displays = refreshed;
    Displays first, second;
    QList<int> order;
    DesktopActions::queryDisplaysBrightness([&](Displays displays) { first = displays; order.append(1); });
    DesktopActions::queryDisplaysBrightness([&](Displays displays) { second = displays; order.append(2); });
    check(fake.queries == 1 && order.isEmpty(), "simultaneous deferred queries coalesce without early callbacks");
    auto duplicateReply = fake.pending[0];
    fake.reply(0, refreshed);
    duplicateReply(old);
    check(order == QList<int>({1, 2}) && first.size() == 2 && second.size() == 2
              && first[1].id == QLatin1String("new") && second[1].isPrimary,
          "query wave preserves callback order and ignores repeated stale completion");

    auto readOnly = refreshed;
    readOnly[0].controllable = false;
    fake.displays = readOnly;
    DesktopActions::queryDisplaysBrightness([](Displays) {});
    DesktopActions::setDisplayBrightness(QStringLiteral("removed"), 90);
    fake.reply(1, readOnly);
    DesktopActions::setDisplayBrightness(QStringLiteral("left"), 91);
    check(fake.queries == 2 && fake.setCalls == 0, "explicit refresh updates removals and read-only status");
    DesktopActions::setBrightness(56);
    check(fake.writes.size() == 1 && wrote(fake, 0, "new", 56),
          "cached legacy setter uses the refreshed primary");

    const Displays newest = {display("latest", 48, true)};
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        check(displays.size() == 2, "first callback sees its completed query result");
        fake.displays = newest;
        fake.deferred = false;
        const auto result = snapshot();
        check(result.size() == 1 && result[0].id == QLatin1String("latest"),
              "reentrant explicit query refreshes immediately");
    });
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        check(displays.size() == 1 && displays[0].id == QLatin1String("latest"),
              "remaining wave callbacks observe a newer completed result");
    });
    auto staleReply = fake.pending[2];
    fake.reply(2, refreshed);
    staleReply(old);
    DesktopActions::setBrightness(81);
    check(fake.queries == 4 && wrote(fake, 1, "latest", 81),
          "stale wave completion cannot resurrect an old primary");
}

void reentrantWriteChecks()
{
    FakeBackend fake;
    fake.deferred = true;
    Injection injection(fake);
    DesktopActions::queryDisplaysBrightness([&](Displays) {
        fake.displays = {display("left", 20, false, false), display("new", 60, true)};
        fake.deferred = false;
        snapshot();
        DesktopActions::setBrightness(83);
    });
    DesktopActions::setDisplayBrightness(QStringLiteral("left"), 91);
    DesktopActions::setBrightness(12);
    DesktopActions::setDisplayBrightness(QStringLiteral("new"), 7);
    fake.reply(0, {display("left", 20, true), display("new", 60)});
    check(fake.queries == 2 && fake.writes.size() == 1 && wrote(fake, 0, "new", 83),
          "callback refresh and newer write invalidate queued old permissions, primary and intents");
}

void generationChecks()
{
    FakeBackend old, replacement;
    old.deferred = true;
    replacement.displays = {display("replacement", 64, true)};
    Injection injection(old);
    int callbacks = 0;
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        ++callbacks;
        check(displays.isEmpty(), "old-generation query completes empty");
    }); // 0
    DesktopActions::setDisplayBrightness(QStringLiteral("old"), 80);
    DesktopActions::setBrightness(80);
    check(old.queries == 1, "invalidated initial work shared a single discovery");
    DesktopActions::setDisplayBrightnessBackendForTesting(&replacement);
    old.reply(0, {display("old", 22, true)});
    check(callbacks == 1 && old.writes.isEmpty() && replacement.writes.isEmpty(),
          "backend replacement invalidates queries and both mutation APIs");
    legacyState(64, true);

    DesktopActions::setDisplayBrightnessBackendForTesting(&old);
    DesktopActions::setBrightness(91); // 1
    DesktopActions::setDisplayBrightnessBackendForTesting(&old);
    old.reply(1, {display("old", 22, true)});
    check(old.writes.isEmpty(), "reinjection of the same pointer starts a new generation");
    DesktopActions::setBrightness(91); // 2
    DesktopActions::setDisplayBrightnessBackendForTesting(nullptr);
    old.reply(2, {display("old", 22, true)});
    check(!DesktopActions::hasDisplayBrightnessBackendForTesting() && old.writes.isEmpty(),
          "null reset drops outstanding mutations without touching physical hardware");
}

void workerCompletionChecks()
{
    FakeBackend fake;
    fake.deferred = true;
    Injection injection(fake);
    bool completed = false;
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        completed = true;
        check(QThread::currentThread() == QCoreApplication::instance()->thread(),
              "worker backend completion is delivered on application thread");
        check(displays.size() == 1 && displays[0].percent == 48, "worker completion preserves result");
    });
    auto callback = std::move(fake.pending[0]);
    auto *worker = QThread::create([callback = std::move(callback)] {
        callback({display("worker", 48, true)});
    });
    worker->start();
    worker->wait();
    delete worker;
    check(!completed, "worker completion waits for application thread dispatch");
    QCoreApplication::processEvents();
    check(completed, "queued fake completion is delivered");
}

void reentrantResetChecks()
{
    FakeBackend old, replacement;
    old.deferred = true;
    old.displays = {display("old", 20, true)};
    replacement.displays = {display("replacement", 60, true)};
    Injection injection(old);
    QList<int> order;
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        order.append(1);
        check(displays.size() == 1, "first callback sees the old generation before reset");
        DesktopActions::setDisplayBrightnessBackendForTesting(&replacement);
    });
    DesktopActions::queryDisplaysBrightness([&](Displays displays) {
        order.append(2);
        check(displays.isEmpty(), "reset within a wave invalidates subsequent callbacks");
    });
    DesktopActions::setBrightness(90);
    DesktopActions::setDisplayBrightness(QStringLiteral("old"), 80);
    old.reply(0, old.displays);
    check(old.queries == 1 && order == QList<int>({1, 2})
              && old.writes.isEmpty() && replacement.writes.isEmpty(),
          "reset during callback cannot dispatch old intents to either backend");
    DesktopActions::setBrightness(71);
    check(replacement.queries == 1 && replacement.writes.size() == 1
              && wrote(replacement, 0, "replacement", 71),
          "replacement generation discovers and applies its own initial intent");
}

void hardwareGuardChecks()
{
    // Exercise the guard with and without the explicit opt-out, always keeping
    // offscreen active so no physical backend is ever resolved by this test.
    DesktopActions::setDisplayBrightnessBackendForTesting(nullptr);
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
    check(snapshot().isEmpty(), "hardware opt-out returns empty topology");
    legacyState(50, false);
    DesktopActions::setBrightness(60);
    DesktopActions::setDisplayBrightness(QStringLiteral("physical-must-not-be-used"), 60);
    qunsetenv("FLOATINGBALL_TEST_NO_HARDWARE");
    check(snapshot().isEmpty(), "offscreen independently blocks physical query");
    DesktopActions::setBrightness(60);
    DesktopActions::setDisplayBrightness(QStringLiteral("physical-must-not-be-used"), 60);
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
}
} // namespace

static_assert(std::is_aggregate_v<DisplayBrightnessInfo>);

int main(int argc, char **argv)
{
    // Deliberately no QTest, native probing, widgets or real backend calls.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
    audioCoreApplicationGuardChecks(argc, argv);
    QGuiApplication app(argc, argv);
    audioIsolationChecks();
    deviceCountChecks();
    normalizationChecks();
    cachedDispatchChecks();
    staleTargetChecks();
    initialWriteChecks();
    asyncTopologyChecks();
    reentrantWriteChecks();
    generationChecks();
    workerCompletionChecks();
    reentrantResetChecks();
    hardwareGuardChecks();
    return failures ? 1 : 0;
}
