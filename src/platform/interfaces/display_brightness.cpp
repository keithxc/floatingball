#include "desktopactions.h"
#include "desktop_hardware_policy_p.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QHash>
#include <QMetaObject>
#include <QThread>
#include <memory>
#include <utility>

namespace {
using Displays = QList<DisplayBrightnessInfo>;
using QueryCallback = std::function<void(Displays)>;

struct QueryWave {
    bool completed = false;
    QList<QueryCallback> callbacks;
};

struct Generation {
    DisplayBrightnessBackend *testing = nullptr;
    quint64 nextQuery = 0;
    quint64 acceptedQuery = 0;
    bool hasInventory = false;
    Displays displays;
    std::weak_ptr<QueryWave> query;
    quint64 nextWrite = 0;
    quint64 legacyWrite = 0;
    QHash<QString, quint64> writes;
};

std::shared_ptr<Generation> &generation()
{
    static auto current = std::make_shared<Generation>();
    return current;
}

bool hardwareAllowed()
{
    return qobject_cast<QGuiApplication *>(QCoreApplication::instance())
        && !DesktopActions::Detail::isHardwareTestMode();
}

DisplayBrightnessBackend *backendFor(const std::shared_ptr<Generation> &state)
{
    if (state != generation()) return nullptr;
    // Injection always wins, even in offscreen/minimal and hardware-disabled tests.
    if (state->testing) return state->testing;
    return hardwareAllowed() ? &platformDisplayBrightnessBackend() : nullptr;
}

void onApplicationThread(std::function<void()> completion)
{
    auto *app = QCoreApplication::instance();
    if (app && QThread::currentThread() != app->thread())
        QMetaObject::invokeMethod(app, std::move(completion), Qt::QueuedConnection);
    else
        completion();
}

Displays normalize(Displays displays)
{
    QHash<QString, int> counts;
    for (const auto &display : displays) ++counts[display.id];
    for (auto &display : displays) {
        display.percent = qBound(0, display.percent, 100);
        if (display.id.isEmpty() || counts.value(display.id) != 1)
            display.controllable = false;
    }
    return displays;
}

void queryTopology(std::shared_ptr<Generation> state, QueryCallback callback)
{
    if (auto request = state->query.lock()) {
        request->callbacks.append(std::move(callback));
        return;
    }
    auto *backend = backendFor(state);
    const auto serial = ++state->nextQuery;
    auto request = std::make_shared<QueryWave>();
    request->callbacks.append(std::move(callback));
    state->query = request;
    auto complete = [state, backend, serial, request](Displays displays) mutable {
        onApplicationThread([state, backend, serial, request, displays = std::move(displays)]() mutable {
            if (std::exchange(request->completed, true)) return;
            // Release the wave before callbacks, so an explicit reentrant query
            // can refresh. Later callbacks must then see that newer inventory.
            state->query.reset();
            if (backendFor(state) == backend && serial > state->acceptedQuery) {
                state->acceptedQuery = serial;
                state->hasInventory = true;
                state->displays = normalize(std::move(displays));
            }
            auto callbacks = std::move(request->callbacks);
            for (auto &callback : callbacks) {
                // Never dereference an old nonowning backend after a reset,
                // including a reset performed by a preceding callback.
                callback(backendFor(state) == backend ? state->displays : Displays{});
            }
        });
    };
    if (backend) backend->query(std::move(complete));
    else complete({});
}

const DisplayBrightnessInfo *legacyDisplay(const Displays &displays)
{
    const DisplayBrightnessInfo *first = nullptr;
    for (const auto &display : displays) {
        if (!display.controllable) continue;
        if (display.isPrimary) return &display;
        if (!first) first = &display;
    }
    return first;
}
} // namespace

namespace DesktopActions {
void setDisplayBrightnessBackendForTesting(DisplayBrightnessBackend *backend)
{
    auto replacement = std::make_shared<Generation>();
    replacement->testing = backend;
    generation() = std::move(replacement);
}

bool hasDisplayBrightnessBackendForTesting()
{
    return generation()->testing != nullptr;
}

void queryDisplaysBrightness(QueryCallback callback)
{
    if (callback) queryTopology(generation(), std::move(callback));
}

void setDisplayBrightness(const QString &id, int percent)
{
    if (id.isEmpty()) return;
    const auto state = generation();
    const auto write = ++state->nextWrite;
    state->writes[id] = write;
    auto apply = [state, id, percent = qBound(0, percent, 100), write](Displays) {
        if (state->writes.value(id) != write) return;
        auto *backend = backendFor(state);
        if (!backend) return;
        const auto *preferred = legacyDisplay(state->displays);
        // A later legacy intent awaiting the same initial inventory also wins
        // over an earlier explicit write to its eventual preferred display.
        if (preferred && preferred->id == id && state->legacyWrite > write) return;
        for (const auto &display : state->displays) {
            if (display.id == id && display.controllable) {
                backend->set(id, percent);
                return;
            }
        }
    };
    if (state->hasInventory) apply({});
    else queryTopology(state, std::move(apply));
}

void queryBrightness(std::function<void(int, bool)> callback)
{
    if (!callback) return;
    queryDisplaysBrightness([callback = std::move(callback)](Displays displays) {
        const auto *display = legacyDisplay(displays);
        callback(display ? display->percent : 50, display != nullptr);
    });
}

void setBrightness(int percent)
{
    const auto state = generation();
    const auto write = ++state->nextWrite;
    state->legacyWrite = write;
    auto apply = [state, percent = qBound(0, percent, 100), write](Displays) {
        if (state->legacyWrite != write) return;
        auto *backend = backendFor(state);
        const auto *display = legacyDisplay(state->displays);
        if (!backend || !display || state->writes.value(display->id) > write) return;
        const auto id = display->id;
        state->writes[id] = write;
        backend->set(id, percent);
    };
    if (state->hasInventory) apply({});
    else queryTopology(state, std::move(apply));
}
} // namespace DesktopActions
