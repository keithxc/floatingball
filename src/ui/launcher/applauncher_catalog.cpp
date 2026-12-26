#include "applauncher.h"

#include <QCollator>
#include <QLineEdit>
#include <QLocale>
#include <QSettings>
#include <algorithm>
#include <limits>

namespace {
int compareAppNamesAlpha(const QString &a, const QString &b)
{
    static const QCollator collator = [] {
        QCollator c(QLocale(QLocale::Chinese, QLocale::China));
        c.setCaseSensitivity(Qt::CaseInsensitive);
        return c;
    }();
    const QChar sa = AppLauncherWave::sectionCharFor(a);
    const QChar sb = AppLauncherWave::sectionCharFor(b);
    const bool aAlpha = sa >= QLatin1Char('A') && sa <= QLatin1Char('Z');
    const bool bAlpha = sb >= QLatin1Char('A') && sb <= QLatin1Char('Z');
    if (aAlpha != bAlpha) return aAlpha ? -1 : 1;
    if (sa != sb) return sa < sb ? -1 : 1;
    return collator.compare(a, b);
}
} // namespace

QStringList AppLauncherPopover::visibleAppIds() const
{
    QStringList ids;
    ids.reserve(m_filteredApps.size());
    for (const DockAppEntry &e : m_filteredApps) ids.append(e.id);
    return ids;
}

void AppLauncherPopover::loadLaunchCounts()
{
    m_launchCounts.clear();
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.beginGroup(QStringLiteral("launcher/counts"));
    for (const QString &k : s.childKeys()) {
        m_launchCounts.insert(k, qMax(0, s.value(k).toInt()));
    }
    s.endGroup();
}

void AppLauncherPopover::bumpLaunchCount(const QString &key)
{
    if (key.isEmpty()) return;
    const int next = static_cast<int>(qMin<qint64>(std::numeric_limits<int>::max(),
        static_cast<qint64>(m_launchCounts.value(key, 0)) + 1));
    m_launchCounts.insert(key, next);
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue(QStringLiteral("launcher/counts/") + key, next);
}

int AppLauncherPopover::launchCountFor(const DockAppEntry &entry) const
{
    return m_launchCounts.value(entry.id, 0);
}

QString AppLauncherPopover::categoryBucketFor(const DockAppEntry &entry)
{
    for (const QString &raw : entry.categories) {
        const QString c = raw.toLower();
        if (c == QLatin1String("development") || c == QLatin1String("ide") || c == QLatin1String("terminalemulator"))
            return QStringLiteral("dev");
        if (c == QLatin1String("network") || c == QLatin1String("webbrowser") ||
            c == QLatin1String("instantmessaging") || c == QLatin1String("email"))
            return QStringLiteral("net");
        if (c == QLatin1String("audiovideo") || c == QLatin1String("audio") ||
            c == QLatin1String("video") || c == QLatin1String("graphics"))
            return QStringLiteral("media");
        if (c == QLatin1String("office") || c == QLatin1String("education"))
            return QStringLiteral("office");
        if (c == QLatin1String("game"))
            return QStringLiteral("game");
        if (c == QLatin1String("settings") || c == QLatin1String("system"))
            return QStringLiteral("system");
    }
    return QStringLiteral("util");
}

void AppLauncherPopover::reloadCatalog()
{
    m_allApps.clear();
    if (!m_dockModel) return;

    QHash<QString, DockAppEntry> runningByTarget;
    QHash<QString, DockAppEntry> runningById;
    const QList<DockAppEntry> dockList = m_dockModel->dockApps(64, false, true);
    for (const DockAppEntry &d : dockList) {
        if (!d.running) continue;
        if (!d.launchTarget.isEmpty() && !runningByTarget.contains(d.launchTarget))
            runningByTarget.insert(d.launchTarget, d);
        if (!d.id.isEmpty() && !runningById.contains(d.id.toLower()))
            runningById.insert(d.id.toLower(), d);
    }

    QList<DockAppEntry> installed = m_dockModel->installedApps(512);
    for (DockAppEntry &e : installed) {
        if (runningByTarget.contains(e.launchTarget)) {
            const DockAppEntry &live = runningByTarget.value(e.launchTarget);
            e.running = true;
            e.active = live.active;
            e.windowId = live.windowId;
        } else if (runningById.contains(e.id.toLower())) {
            const DockAppEntry &live = runningById.value(e.id.toLower());
            e.running = true;
            e.active = live.active;
            e.windowId = live.windowId;
        }
    }

    m_allApps = installed;
    rebuildCategoryBar();
    applyFilter();
}

void AppLauncherPopover::applyFilter()
{
    const QString query = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    m_filteredApps.clear();

    if (!query.isEmpty()) {
        struct Scored {
            DockAppEntry entry;
            int score = 0;
        };
        QList<Scored> matches;
        const QString qLo = query.toLower();
        for (const DockAppEntry &e : m_allApps) {
            const QString nLo = e.name.toLower();
            const QString idLo = e.id.toLower();
            const QString kwLo = e.keywords.toLower();
            int score = 0;
            if (nLo == qLo || idLo == qLo) score = 100;
            else if (nLo.startsWith(qLo)) score = 85;
            else if (idLo.startsWith(qLo)) score = 75;
            else if (nLo.contains(qLo)) score = 60;
            else if (idLo.contains(qLo)) score = 50;
            else if (kwLo.contains(qLo)) score = 35;
            if (score > 0) {
                score += qMin(15, qMin(8, launchCountFor(e)) * 2) + (e.running ? 6 : 0) + (e.pinned ? 5 : 0);
                matches.append({e, score});
            }
        }
        std::sort(matches.begin(), matches.end(), [](const Scored &a, const Scored &b) {
            if (a.score != b.score) return a.score > b.score;
            return compareAppNamesAlpha(a.entry.name, b.entry.name) < 0;
        });
        for (const Scored &m : matches) m_filteredApps.append(m.entry);
    } else {
        for (const DockAppEntry &e : m_allApps) {
            if (m_activeCategory == QLatin1String("all")) {
                m_filteredApps.append(e);
            } else if (m_activeCategory == QLatin1String("top")) {
                if (e.pinned || e.running || launchCountFor(e) > 0)
                    m_filteredApps.append(e);
            } else if (categoryBucketFor(e) == m_activeCategory) {
                m_filteredApps.append(e);
            }
        }

        if (m_activeCategory == QLatin1String("top")) {
            std::stable_sort(m_filteredApps.begin(), m_filteredApps.end(), [this](const DockAppEntry &a, const DockAppEntry &b) {
                if (a.pinned != b.pinned) return a.pinned;
                if (a.running != b.running) return a.running;
                const int ca = launchCountFor(a);
                const int cb = launchCountFor(b);
                if (ca != cb) return ca > cb;
                return compareAppNamesAlpha(a.name, b.name) < 0;
            });
        } else {
            // Keep pinned apps first only in All (Layout A top mini-grid); other categories render
            // a single strictly A-Z / Pinyin list so every letter section matches the wave rail 1:1.
            const bool pinFirst = (m_activeCategory == QLatin1String("all"));
            std::stable_sort(m_filteredApps.begin(), m_filteredApps.end(), [this, pinFirst](const DockAppEntry &a, const DockAppEntry &b) {
                if (pinFirst && a.pinned != b.pinned) return a.pinned;
                if (pinFirst && a.pinned && b.pinned) {
                    const int ca = launchCountFor(a);
                    const int cb = launchCountFor(b);
                    if (ca != cb) return ca > cb;
                }
                return compareAppNamesAlpha(a.name, b.name) < 0;
            });
        }
    }

    rebuildContent();
}
