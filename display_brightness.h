#pragma once

#include <QList>
#include <QString>
#include <functional>

// IDs are opaque, stable within a backend, and unique in each topology snapshot.
struct DisplayBrightnessInfo {
    QString id;
    QString name;
    bool isPrimary = false;
    bool isBuiltIn = false;
    int percent = 0;
    bool controllable = false;
    QString backend;
};

class DisplayBrightnessBackend {
public:
    virtual ~DisplayBrightnessBackend() = default;
    virtual void query(std::function<void(QList<DisplayBrightnessInfo>)> callback) = 0;
    // Core dispatches from its last confirmed inventory. Before any mutation,
    // validate this exact stable identity and its current permission against
    // the actual target. Removed, replaced, ambiguous or read-only targets must
    // be rejected; never fall back to another display or reuse a stale handle.
    // This target-specific validation does not require a full inventory scan.
    virtual void set(const QString &id, int percent) = 0;
};

// Defined exactly once by the selected platform implementation, never by core.
DisplayBrightnessBackend &platformDisplayBrightnessBackend();

namespace DesktopActions {
// Call these APIs on the application thread. Backend completions are marshalled
// there. The injected backend is nonowning; reset it before destroying it.
// Every reset (including to the same pointer) invalidates outstanding work.
void setDisplayBrightnessBackendForTesting(DisplayBrightnessBackend *backend);
bool hasDisplayBrightnessBackendForTesting();

// Explicit queries refresh inventory; simultaneous callers share one discovery.
// Within a wave callbacks run in request order, using the newest completed
// topology even if an earlier callback starts and completes another refresh.
// Work invalidated by a backend reset completes with an empty list.
void queryDisplaysBrightness(std::function<void(QList<DisplayBrightnessInfo>)> callback);
// Setters use the latest confirmed inventory, querying once if none exists.
// Initial pending writes coalesce by ID (including the legacy preferred target).
// Unknown, ambiguous and cached read-only IDs are no-ops; the backend revalidates
// the actual target before setting. Refresh explicitly to discover new topology.
void setDisplayBrightness(const QString &id, int percent);
} // namespace DesktopActions
