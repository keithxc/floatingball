#include "appdock.h"
#include "systemstatus.h"
#include "uiicons.h"

#include <QAtomicInt>
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QPair>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#ifdef FLOATINGBALL_XCB
#include <xcb/xcb.h>
#endif
#endif

#ifdef Q_OS_MACOS
namespace AppDockMac {
QList<DockAppEntry> runningApps();
QList<DockAppEntry> openWindowsFast();
QStringList systemDockPinnedPaths();
QList<DockAppEntry> installedApps(int maxCount);
bool refreshInstalledCatalog(bool force);
DockAppEntry entryForPath(const QString &appPath, bool pinned);
DesktopActions::Outcome activateOrLaunch(const DockAppEntry &entry);
DesktopActions::Outcome toggleOrActivate(const DockAppEntry &entry);
DesktopActions::Outcome minimizeAllWindows();
DesktopActions::Outcome quitApp(const DockAppEntry &entry);
bool activateWindow(const DockAppEntry &entry, DesktopActions::Outcome *out);
bool minimizeWindow(const DockAppEntry &entry, DesktopActions::Outcome *out);
bool closeWindow(const DockAppEntry &entry, DesktopActions::Outcome *out);
bool launchByBundleId(const QString &bundleId, DesktopActions::Outcome *out);
void *installWorkspaceObservers(AppDockModel *model);
void removeWorkspaceObservers(void *token);
} // namespace AppDockMac
#endif

namespace {

QString normalizeTarget(const QString &target)
{
    QString clean = target.trimmed();
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
        clean.chop(1);
    return clean;
}

QIcon decodeNetWmIconData(const uint32_t *data, size_t count)
{
    if (!data || count < 3) return {};
    QMap<QPair<int, int>, QImage> bySize;
    size_t idx = 0;
    while (idx + 2 <= count) {
        const uint32_t w = data[idx];
        const uint32_t h = data[idx + 1];
        idx += 2;
        if (w == 0 || h == 0 || w > 1024 || h > 1024) break;
        const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
        if (pixels > count - idx) break;

        QImage img(static_cast<int>(w), static_cast<int>(h), QImage::Format_ARGB32);
        bool hasVisiblePixel = false;
        for (uint32_t y = 0; y < h; ++y) {
            auto *dst = reinterpret_cast<QRgb *>(img.scanLine(static_cast<int>(y)));
            const uint32_t *src = data + idx + static_cast<size_t>(y) * static_cast<size_t>(w);
            for (uint32_t x = 0; x < w; ++x) {
                const uint32_t px = src[x];
                if ((px >> 24) != 0) hasVisiblePixel = true;
                dst[x] = static_cast<QRgb>(px);
            }
        }
        idx += pixels;
        if (hasVisiblePixel) {
            bySize.insert(qMakePair(static_cast<int>(w), static_cast<int>(h)), img);
        }
    }
    if (bySize.isEmpty()) return {};
    QIcon icon;
    for (auto it = bySize.constBegin(); it != bySize.constEnd(); ++it) {
        const QPixmap pm = QPixmap::fromImage(it.value());
        if (!pm.isNull()) icon.addPixmap(pm);
    }
    return icon;
}

#ifndef Q_OS_MACOS
struct DesktopFileInfo {
    QString id;
    QString name;
    QString genericName;
    QString keywords;
    QStringList categories;
    QString execCmd;
    QString workingDir;
    QString iconName;
    QString wmClass;
    QString desktopPath;
};

void ensureLinuxIconThemeConfigured(bool forceRefresh = false)
{
    static bool configured = false;
    if (configured && !forceRefresh) return;
    configured = true;

    QStringList search = QIcon::themeSearchPaths();
    const QString user = qEnvironmentVariable("USER");
    const QStringList extraDirs{
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/icons"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons"),
        QDir::homePath() + QStringLiteral("/.nix-profile/share/icons"),
        QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/icons"),
        QStringLiteral("/run/current-system/sw/share/icons"),
        QStringLiteral("/usr/share/icons"),
        QStringLiteral("/usr/share/pixmaps")
    };
    bool changed = false;
    for (const QString &d : extraDirs) {
        if (QDir(d).exists() && !search.contains(d)) {
            search.append(d);
            changed = true;
        }
    }
    if (changed || !forceRefresh) {
        QIcon::setThemeSearchPaths(search);
    }

    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor")) {
        for (const QString &candidate : {QStringLiteral("breeze-dark"), QStringLiteral("breeze"),
                                         QStringLiteral("Adwaita"), QStringLiteral("hicolor")}) {
            bool found = false;
            for (const QString &root : search) {
                if (QDir(root + QLatin1Char('/') + candidate).exists()) {
                    found = true;
                    break;
                }
            }
            if (found) {
                QIcon::setThemeName(candidate);
                break;
            }
        }
    }
    if (QIcon::fallbackThemeName().isEmpty()) {
        QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    }
}

QHash<QString, QIcon> &linuxIconCache()
{
    static QHash<QString, QIcon> cache;
    return cache;
}

QString stripExecFieldCodes(QString exec)
{
    static const QStringList codes{
        QStringLiteral("%f"), QStringLiteral("%F"),
        QStringLiteral("%u"), QStringLiteral("%U"),
        QStringLiteral("%i"), QStringLiteral("%c"), QStringLiteral("%k")
    };
    for (const QString &code : codes) exec.remove(code);
    return exec.simplified();
}

bool parseDesktopFile(const QString &path, DesktopFileInfo *out, bool *explicitlyHiddenOut = nullptr)
{
    if (explicitlyHiddenOut) *explicitlyHiddenOut = false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QTextStream in(&f);
    bool inDesktopEntry = false;
    bool noDisplay = false;
    bool hidden = false;
    QString type;
    QString name;
    QString zhName;
    QString genericName;
    QString zhGenericName;
    QString keywords;
    QString zhKeywords;
    QString categoriesRaw;
    QString exec;
    QString workingDir;
    QString icon;
    QString wmClass;

    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QLatin1Char('['))) {
            inDesktopEntry = (line == QLatin1String("[Desktop Entry]"));
            continue;
        }
        if (!inDesktopEntry) continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Type")) type = val;
        else if (key == QLatin1String("NoDisplay")) noDisplay = (val == QLatin1String("true"));
        else if (key == QLatin1String("Hidden")) hidden = (val == QLatin1String("true"));
        else if (key == QLatin1String("Name")) name = val;
        else if (key == QLatin1String("Name[zh_CN]")) zhName = val;
        else if (key == QLatin1String("GenericName")) genericName = val;
        else if (key == QLatin1String("GenericName[zh_CN]")) zhGenericName = val;
        else if (key == QLatin1String("Keywords")) keywords = val;
        else if (key == QLatin1String("Keywords[zh_CN]")) zhKeywords = val;
        else if (key == QLatin1String("Categories")) categoriesRaw = val;
        else if (key == QLatin1String("Exec")) exec = val;
        else if (key == QLatin1String("Path")) workingDir = val;
        else if (key == QLatin1String("Icon")) icon = val;
        else if (key == QLatin1String("StartupWMClass")) wmClass = val;
    }

    if (noDisplay || hidden) {
        if (explicitlyHiddenOut) *explicitlyHiddenOut = true;
        return false;
    }
    if (type != QLatin1String("Application") || exec.isEmpty())
        return false;
    const QString displayName = !zhName.isEmpty() ? zhName : name;
    if (displayName.isEmpty()) return false;
    if (displayName.compare(QStringLiteral("FloatingBall"), Qt::CaseInsensitive) == 0)
        return false;

    out->id = QFileInfo(path).completeBaseName();
    out->name = displayName;
    out->genericName = !zhGenericName.isEmpty() ? zhGenericName : genericName;
    QStringList kwParts;
    if (!name.isEmpty() && name != displayName) kwParts.append(name);
    if (!genericName.isEmpty()) kwParts.append(genericName);
    if (!zhGenericName.isEmpty()) kwParts.append(zhGenericName);
    if (!keywords.isEmpty()) kwParts.append(keywords);
    if (!zhKeywords.isEmpty()) kwParts.append(zhKeywords);
    out->keywords = kwParts.join(QLatin1Char(' '));
    out->categories = categoriesRaw.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    out->execCmd = stripExecFieldCodes(exec);
    out->workingDir = workingDir;
    out->iconName = icon;
    out->wmClass = wmClass;
    out->desktopPath = path;
    return true;
}

QIcon resolveLinuxIconOrNull(const QString &iconName)
{
    ensureLinuxIconThemeConfigured();
    QHash<QString, QIcon> &iconCache = linuxIconCache();
    const QString trimmed = iconName.trimmed();
    if (trimmed.isEmpty()) return {};

    const auto tryName = [&](const QString &candidate) -> QIcon {
        if (candidate.isEmpty()) return {};
        const auto it = iconCache.constFind(candidate);
        if (it != iconCache.constEnd()) return it.value();

        if (QFileInfo::exists(candidate)) {
            QIcon ico(candidate);
            if (!ico.isNull()) { iconCache.insert(candidate, ico); return ico; }
        }
        QIcon themed = QIcon::fromTheme(candidate);
        if (!themed.isNull()) { iconCache.insert(candidate, themed); return themed; }

        // Direct fallback scan across NixOS / Flatpak / Breeze / hicolor icon directories
        const QString user = qEnvironmentVariable("USER");
        const QStringList roots{
            QDir::homePath() + QStringLiteral("/.local/share/icons"),
            QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/icons"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons"),
            QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/icons"),
            QStringLiteral("/run/current-system/sw/share/icons"),
            QStringLiteral("/run/current-system/sw/share/pixmaps"),
            QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/pixmaps"),
            QStringLiteral("/usr/share/icons"),
            QStringLiteral("/usr/share/pixmaps")
        };
        static const QStringList subpaths{
            QStringLiteral(""),
            QStringLiteral("/hicolor/scalable/apps"),
            QStringLiteral("/hicolor/512x512/apps"),
            QStringLiteral("/hicolor/256x256/apps"),
            QStringLiteral("/hicolor/128x128/apps"),
            QStringLiteral("/hicolor/96x96/apps"),
            QStringLiteral("/hicolor/72x72/apps"),
            QStringLiteral("/hicolor/64x64/apps"),
            QStringLiteral("/hicolor/48x48/apps"),
            QStringLiteral("/hicolor/32x32/apps"),
            QStringLiteral("/hicolor/16x16/apps"),
            QStringLiteral("/breeze-dark/apps/64"),
            QStringLiteral("/breeze-dark/apps/48"),
            QStringLiteral("/breeze-dark/apps/32"),
            QStringLiteral("/breeze/apps/64"),
            QStringLiteral("/breeze/apps/48"),
            QStringLiteral("/breeze/apps/32"),
            QStringLiteral("/breeze-dark/categories/32"),
            QStringLiteral("/breeze/categories/32"),
            QStringLiteral("/breeze-dark/preferences/32"),
            QStringLiteral("/breeze/preferences/32"),
            QStringLiteral("/breeze-dark/places/48"),
            QStringLiteral("/breeze/places/48"),
            QStringLiteral("/Adwaita/scalable/apps")
        };
        static const QStringList exts{QStringLiteral(".svg"), QStringLiteral(".png"), QStringLiteral(".xpm")};
        for (const QString &root : roots) {
            if (!QDir(root).exists()) continue;
            for (const QString &sub : subpaths) {
                for (const QString &ext : exts) {
                    const QString cand = root + sub + QLatin1Char('/') + candidate + ext;
                    if (QFileInfo::exists(cand)) {
                        QIcon ico(cand);
                        if (!ico.isNull()) { iconCache.insert(candidate, ico); return ico; }
                    }
                }
            }
        }
        return {};
    };

    QIcon found = tryName(trimmed);
    if (!found.isNull()) return found;
    const QString lower = trimmed.toLower();
    if (lower != trimmed) {
        found = tryName(lower);
        if (!found.isNull()) {
            iconCache.insert(trimmed, found);
            return found;
        }
    }
    return {};
}

QIcon resolveLinuxIcon(const QString &iconName)
{
    QIcon found = resolveLinuxIconOrNull(iconName);
    if (!found.isNull()) return found;
    return FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
}

QStringList &testDesktopSearchDirs()
{
    static QStringList dirs;
    return dirs;
}

bool &hasTestDesktopSearchDirs()
{
    static bool enabled = false;
    return enabled;
}

QStringList linuxDesktopDirs()
{
    if (hasTestDesktopSearchDirs()) return testDesktopSearchDirs();
    const QString user = qEnvironmentVariable("USER");
    QStringList raw{
        QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
        QDir::homePath() + QStringLiteral("/.local/share/applications"),
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QDir::homePath() + QStringLiteral("/.nix-profile/share/applications"),
        QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/applications"),
        QStringLiteral("/run/current-system/sw/share/applications"),
        QStringLiteral("/usr/share/applications")
    };
    QStringList dirs;
    for (const QString &d : raw) {
        const QString clean = normalizeTarget(d);
        if (!clean.isEmpty() && !dirs.contains(clean)) dirs.append(clean);
    }
    return dirs;
}

// Fast NixOS-aware fingerprint of all XDG .desktop directories:
// - canonicalFilePath() instantly catches atomic NixOS symlink swaps on
//   /run/current-system/sw/share/applications and /etc/profiles/per-user/$USER
//   even though /nix/store directory mtimes are fixed at 1970-01-01.
// - Mutable directories (e.g. ~/.local/share/applications, Flatpak exports)
//   also fingerprint their *.desktop filenames, resolved targets, sizes, and mtimes.
QString linuxDesktopCatalogFingerprint()
{
    QStringList parts;
    for (const QString &dirPath : linuxDesktopDirs()) {
        QFileInfo di(dirPath);
        if (!di.exists() || !di.isDir()) {
            parts.append(dirPath + QStringLiteral("|0"));
            continue;
        }
        const QString canonical = di.canonicalFilePath();
        const qint64 dirMtime = di.lastModified().toMSecsSinceEpoch();
        parts.append(QStringLiteral("%1|1|%2|%3").arg(dirPath, canonical).arg(dirMtime));

        if (!canonical.startsWith(QLatin1String("/nix/store/"))) {
            QDir dir(dirPath);
            const QFileInfoList files = dir.entryInfoList(
                {QStringLiteral("*.desktop")}, QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            for (const QFileInfo &fi : files) {
                parts.append(QStringLiteral("%1=%2:%3:%4")
                                 .arg(fi.fileName(), fi.canonicalFilePath())
                                 .arg(fi.size())
                                 .arg(fi.lastModified().toMSecsSinceEpoch()));
            }
        }
    }
    return parts.join(QLatin1Char('\n'));
}

QList<DesktopFileInfo> scanLinuxDesktopFiles(int maxCount)
{
    QList<DesktopFileInfo> results;
    QSet<QString> seenNames;
    for (const QString &dirPath : linuxDesktopDirs()) {
        QDir dir(dirPath);
        if (!dir.exists()) continue;
        const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : files) {
            if (results.size() >= maxCount) return results;
            const QString dedupKey = fi.completeBaseName().toLower();
            if (seenNames.contains(dedupKey)) continue;
            DesktopFileInfo info;
            bool explicitlyHidden = false;
            if (!parseDesktopFile(fi.absoluteFilePath(), &info, &explicitlyHidden)) {
                if (explicitlyHidden) seenNames.insert(dedupKey);
                continue;
            }
            seenNames.insert(dedupKey);
            results.append(info);
        }
    }
    return results;
}

struct LinuxDesktopCatalogState {
    QList<DesktopFileInfo> catalog;
    QString fingerprint;
    QElapsedTimer lastCheck;
    bool initialized = false;
};

LinuxDesktopCatalogState &linuxDesktopCatalogState()
{
    static LinuxDesktopCatalogState state;
    return state;
}

bool refreshLinuxDesktopCatalog(bool forceCheck)
{
    LinuxDesktopCatalogState &st = linuxDesktopCatalogState();
    if (!forceCheck && st.initialized && st.lastCheck.isValid() && st.lastCheck.elapsed() < 1500) {
        return false;
    }
    const QString fp = linuxDesktopCatalogFingerprint();
    st.lastCheck.restart();
    if (st.initialized && fp == st.fingerprint) {
        return false;
    }
    st.catalog = scanLinuxDesktopFiles(1024);
    st.fingerprint = fp;
    st.initialized = true;
    linuxIconCache().clear();
    ensureLinuxIconThemeConfigured(true);
    return true;
}

const QList<DesktopFileInfo> &cachedLinuxDesktopCatalog(bool forceCheck = false)
{
    refreshLinuxDesktopCatalog(forceCheck);
    return linuxDesktopCatalogState().catalog;
}

const DesktopFileInfo *matchDesktopFile(const QString &desktopFileName,
                                        const QString &resourceClass,
                                        bool *exactMatchOut = nullptr)
{
    if (exactMatchOut) *exactMatchOut = false;
    const auto &all = cachedLinuxDesktopCatalog();
    auto rawLower = [](const QString &s) { return s.trimmed().toLower(); };
    auto stripDesktop = [](QString s) {
        s = s.trimmed().toLower();
        if (s.endsWith(QLatin1String(".desktop")) && s.size() > 8) s.chop(8);
        return s;
    };
    const QString dfOrig = desktopFileName.trimmed();
    const QString dfRaw = rawLower(desktopFileName);
    const QString df = stripDesktop(desktopFileName);
    const QString cls = stripDesktop(resourceClass);

    for (const DesktopFileInfo &info : all) {
        if ((!dfRaw.isEmpty() && info.id.compare(dfRaw, Qt::CaseInsensitive) == 0) ||
            (!df.isEmpty() && info.id.compare(df, Qt::CaseInsensitive) == 0)) {
            if (exactMatchOut) *exactMatchOut = true;
            return &info;
        }
    }
    for (const DesktopFileInfo &info : all) {
        if (!cls.isEmpty() &&
            (info.id.compare(cls, Qt::CaseInsensitive) == 0 ||
             info.wmClass.compare(cls, Qt::CaseInsensitive) == 0 ||
             info.id.endsWith(QLatin1Char('.') + cls, Qt::CaseInsensitive))) {
            if (exactMatchOut) *exactMatchOut = true;
            return &info;
        }
    }
    if (!cls.isEmpty()) {
        for (const DesktopFileInfo &info : all) {
            if (info.id.contains(cls, Qt::CaseInsensitive) ||
                info.wmClass.contains(cls, Qt::CaseInsensitive) ||
                info.name.contains(cls, Qt::CaseInsensitive) ||
                info.execCmd.contains(cls, Qt::CaseInsensitive))
                return &info;
        }
    }

    // Pass 4 (fallback): helper binaries & multi-word WM_CLASS values
    // (e.g. desktopFile="VirtualBoxVM" / resourceClass="VirtualBox Machine" -> "virtualbox.desktop").
    QString clsFirstToken;
    if (cls.contains(QLatin1Char(' '))) {
        const QString tok = cls.section(QLatin1Char(' '), 0, 0).trimmed();
        if (tok.size() >= 4) clsFirstToken = tok;
    }
    QString dfStripped = df;
    static const QStringList helperSuffixes{
        QStringLiteral("-wrapped"), QStringLiteral("-bin"),
        QStringLiteral("-gui"), QStringLiteral("_gui"),
        QStringLiteral("vm")
    };
    for (const QString &suf : helperSuffixes) {
        if (dfStripped.endsWith(suf) && dfStripped.size() - suf.size() >= 4) {
            dfStripped.chop(suf.size());
            break;
        }
    }

    auto matchesToken = [&](const QString &cand) -> bool {
        if (cand.size() < 4) return false;
        if (!clsFirstToken.isEmpty() && cand == clsFirstToken) return true;
        if (!dfStripped.isEmpty() && dfStripped != df && cand == dfStripped) return true;
        if (!df.isEmpty() && df.startsWith(cand)) {
            if (df.size() == cand.size()) return true;
            const QChar nextLower = df.at(cand.size());
            const bool sepBoundary = (nextLower == QLatin1Char('-') || nextLower == QLatin1Char('_') ||
                                      nextLower == QLatin1Char('.') || nextLower == QLatin1Char(' '));
            const bool camelBoundary = (cand.size() < dfOrig.size() && dfOrig.at(cand.size()).isUpper());
            if (sepBoundary || camelBoundary || cand.size() >= 6) return true;
        }
        return false;
    };

    const DesktopFileInfo *best = nullptr;
    int bestScore = 0;
    for (const DesktopFileInfo &info : all) {
        const QString idLower = info.id.toLower();
        const QString idTail = idLower.contains(QLatin1Char('.'))
                                   ? idLower.section(QLatin1Char('.'), -1)
                                   : idLower;
        QString execFirst = info.execCmd.trimmed().section(QLatin1Char(' '), 0, 0);
        execFirst.remove(QLatin1Char('"')).remove(QLatin1Char('\''));
        const QString execBase = QFileInfo(execFirst).fileName().toLower();

        int score = 0;
        if (matchesToken(idTail)) {
            score = idTail.size() * 2 + 1;
        } else if (matchesToken(execBase)) {
            score = execBase.size() * 2;
        }
        if (score > bestScore) {
            bestScore = score;
            best = &info;
        }
    }
    return best;
}

QStringList defaultLinuxPinnedDesktops()
{
    static const QStringList preferredKeywords{
        QStringLiteral("dolphin"), QStringLiteral("konsole"), QStringLiteral("alacritty"),
        QStringLiteral("kitty"), QStringLiteral("google-chrome"), QStringLiteral("chromium"),
        QStringLiteral("firefox"), QStringLiteral("code"), QStringLiteral("systemsettings"),
        QStringLiteral("kate"), QStringLiteral("obsidian")
    };
    const QList<DesktopFileInfo> &all = cachedLinuxDesktopCatalog();
    QStringList chosen;
    for (const QString &kw : preferredKeywords) {
        for (const DesktopFileInfo &info : all) {
            if (info.id.contains(kw, Qt::CaseInsensitive) && !chosen.contains(info.desktopPath)) {
                chosen.append(info.desktopPath);
                break;
            }
        }
        if (chosen.size() >= 8) break;
    }
    if (chosen.isEmpty()) {
        for (const DesktopFileInfo &info : all) {
            chosen.append(info.desktopPath);
            if (chosen.size() >= 6) break;
        }
    }
    return chosen;
}

#ifdef Q_OS_LINUX
QString sanitizeKWinId(const QString &raw)
{
    QString out;
    for (QChar ch : raw) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('{') ||
            ch == QLatin1Char('}') || ch == QLatin1Char('_'))
            out.append(ch);
    }
    return out;
}

void runOneShotKWinScript(const QString &pluginName, const QString &jsBody)
{
    static QAtomicInt s_seq{0};
    const int seq = s_seq.fetchAndAddRelaxed(1) + 1;
    const QString uniqueName = QStringLiteral("%1_%2").arg(pluginName).arg(seq);
    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString base = runtimeDir.isEmpty() ? QDir::tempPath() : runtimeDir;
    const QString scriptPath = base + QLatin1Char('/') + uniqueName + QStringLiteral(".js");
    QFile f(scriptPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    f.write(jsBody.toUtf8());
    f.close();

    auto bus = QDBusConnection::sessionBus();
    auto load = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
        QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("loadScript"));
    load.setArguments({scriptPath, uniqueName});
    auto *lw = new QDBusPendingCallWatcher(bus.asyncCall(load, 500));
    QObject::connect(lw, &QDBusPendingCallWatcher::finished, lw, [lw, scriptPath, uniqueName] {
        const QDBusPendingReply<int> reply = *lw;
        lw->deleteLater();
        const int scriptId = reply.isValid() ? reply.value() : -1;
        auto cleanup = [scriptPath, uniqueName] {
            auto ul = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
            ul.setArguments({uniqueName});
            QDBusConnection::sessionBus().asyncCall(ul, 400);
            QFile::remove(scriptPath);
        };
        if (scriptId < 0) {
            cleanup();
            return;
        }
        auto runMsg = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"),
            QStringLiteral("/Scripting/Script%1").arg(scriptId),
            QStringLiteral("org.kde.kwin.Script"),
            QStringLiteral("run"));
        auto *rw = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(runMsg, 500));
        QObject::connect(rw, &QDBusPendingCallWatcher::finished, rw, [rw, cleanup] {
            rw->deleteLater();
            cleanup();
        });
    });
}

#ifdef FLOATINGBALL_XCB
class X11WindowIconSession {
public:
    X11WindowIconSession() = default;
    ~X11WindowIconSession()
    {
        if (m_conn) xcb_disconnect(m_conn);
    }
    X11WindowIconSession(const X11WindowIconSession &) = delete;
    X11WindowIconSession &operator=(const X11WindowIconSession &) = delete;

    QIcon lookupIcon(quint32 pid,
                     const QString &desktopFile,
                     const QString &resClass,
                     const QString &caption)
    {
        ensureLoaded();
        if (!m_conn || m_windows.isEmpty() || m_atomNetWmIcon == XCB_ATOM_NONE) return {};

        xcb_window_t bestWin = XCB_WINDOW_NONE;
        int bestScore = 0;
        for (const WindowMeta &w : m_windows) {
            const bool pidHit = (pid > 0 && w.pid == pid);
            const bool classHit = (!resClass.isEmpty() &&
                                   (w.wmClass.compare(resClass, Qt::CaseInsensitive) == 0 ||
                                    w.wmInstance.compare(resClass, Qt::CaseInsensitive) == 0));
            const bool gtkHit = (!desktopFile.isEmpty() && !w.gtkAppId.isEmpty() &&
                                 w.gtkAppId.compare(desktopFile, Qt::CaseInsensitive) == 0);
            const bool titleExact = (!caption.isEmpty() && !w.title.isEmpty() && w.title == caption);
            const bool titlePartial = (!titleExact && !caption.isEmpty() && !w.title.isEmpty() &&
                                       (caption.contains(w.title, Qt::CaseInsensitive) ||
                                        w.title.contains(caption, Qt::CaseInsensitive)));
            if (!pidHit && !(classHit && (titleExact || titlePartial)) && !(gtkHit && titleExact)) {
                continue;
            }
            const int score = (pidHit ? 100 : 0) +
                              (titleExact ? 50 : (titlePartial ? 20 : 0)) +
                              (classHit ? 30 : 0) +
                              (gtkHit ? 25 : 0);
            if (score > bestScore) {
                bestScore = score;
                bestWin = w.xid;
            }
        }
        if (bestWin == XCB_WINDOW_NONE) return {};

        const xcb_get_property_cookie_t cookie = xcb_get_property(
            m_conn, 0, bestWin, m_atomNetWmIcon, XCB_ATOM_CARDINAL, 0, 524288);
        xcb_get_property_reply_t *reply = xcb_get_property_reply(m_conn, cookie, nullptr);
        if (!reply) return {};

        QIcon icon;
        if (reply->type == XCB_ATOM_CARDINAL && reply->format == 32) {
            const auto *data = static_cast<const uint32_t *>(xcb_get_property_value(reply));
            const size_t count = static_cast<size_t>(xcb_get_property_value_length(reply)) / sizeof(uint32_t);
            icon = decodeNetWmIconData(data, count);
        }
        std::free(reply);
        return icon;
    }

private:
    struct WindowMeta {
        xcb_window_t xid = XCB_WINDOW_NONE;
        quint32 pid = 0;
        QString wmInstance;
        QString wmClass;
        QString gtkAppId;
        QString title;
    };

    void ensureLoaded()
    {
        if (m_loaded) return;
        m_loaded = true;

        if (qEnvironmentVariableIsEmpty("DISPLAY") ||
            QGuiApplication::platformName() == QLatin1String("offscreen")) {
            return;
        }
        m_conn = xcb_connect(nullptr, nullptr);
        if (!m_conn || xcb_connection_has_error(m_conn)) {
            if (m_conn) {
                xcb_disconnect(m_conn);
                m_conn = nullptr;
            }
            return;
        }

        const xcb_setup_t *setup = xcb_get_setup(m_conn);
        if (!setup) return;
        const xcb_screen_iterator_t it = xcb_setup_roots_iterator(setup);
        if (!it.data) return;
        const xcb_window_t root = it.data->root;

        auto reqAtom = [this](const char *name) {
            return xcb_intern_atom(m_conn, 0, static_cast<uint16_t>(std::strlen(name)), name);
        };
        const xcb_intern_atom_cookie_t cClientList = reqAtom("_NET_CLIENT_LIST");
        const xcb_intern_atom_cookie_t cPid = reqAtom("_NET_WM_PID");
        const xcb_intern_atom_cookie_t cNetWmName = reqAtom("_NET_WM_NAME");
        const xcb_intern_atom_cookie_t cGtkAppId = reqAtom("_GTK_APPLICATION_ID");
        const xcb_intern_atom_cookie_t cNetWmIcon = reqAtom("_NET_WM_ICON");

        auto takeAtom = [this](xcb_intern_atom_cookie_t cookie) -> xcb_atom_t {
            xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(m_conn, cookie, nullptr);
            if (!r) return XCB_ATOM_NONE;
            const xcb_atom_t atom = r->atom;
            std::free(r);
            return atom;
        };
        const xcb_atom_t atomClientList = takeAtom(cClientList);
        const xcb_atom_t atomPid = takeAtom(cPid);
        const xcb_atom_t atomNetWmName = takeAtom(cNetWmName);
        const xcb_atom_t atomGtkAppId = takeAtom(cGtkAppId);
        m_atomNetWmIcon = takeAtom(cNetWmIcon);
        if (atomClientList == XCB_ATOM_NONE || m_atomNetWmIcon == XCB_ATOM_NONE) return;

        const xcb_get_property_cookie_t listCookie = xcb_get_property(
            m_conn, 0, root, atomClientList, XCB_ATOM_WINDOW, 0, 512);
        xcb_get_property_reply_t *listReply = xcb_get_property_reply(m_conn, listCookie, nullptr);
        if (!listReply) return;

        QList<xcb_window_t> xids;
        if (listReply->type == XCB_ATOM_WINDOW && listReply->format == 32) {
            const auto *wins = static_cast<const xcb_window_t *>(xcb_get_property_value(listReply));
            const int count = qMin(512, static_cast<int>(xcb_get_property_value_length(listReply) / sizeof(xcb_window_t)));
            xids.reserve(count);
            for (int i = 0; i < count; ++i) xids.append(wins[i]);
        }
        std::free(listReply);
        if (xids.isEmpty()) return;

        struct PendingCookies {
            xcb_window_t xid = XCB_WINDOW_NONE;
            xcb_get_property_cookie_t pid{};
            xcb_get_property_cookie_t wmClass{};
            xcb_get_property_cookie_t netName{};
            xcb_get_property_cookie_t wmName{};
            xcb_get_property_cookie_t gtkAppId{};
        };
        QList<PendingCookies> pending;
        pending.reserve(xids.size());
        for (xcb_window_t xid : xids) {
            PendingCookies pc;
            pc.xid = xid;
            if (atomPid != XCB_ATOM_NONE)
                pc.pid = xcb_get_property(m_conn, 0, xid, atomPid, XCB_ATOM_CARDINAL, 0, 1);
            pc.wmClass = xcb_get_property(m_conn, 0, xid, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 0, 256);
            if (atomNetWmName != XCB_ATOM_NONE)
                pc.netName = xcb_get_property(m_conn, 0, xid, atomNetWmName, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
            pc.wmName = xcb_get_property(m_conn, 0, xid, XCB_ATOM_WM_NAME, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
            if (atomGtkAppId != XCB_ATOM_NONE)
                pc.gtkAppId = xcb_get_property(m_conn, 0, xid, atomGtkAppId, XCB_GET_PROPERTY_TYPE_ANY, 0, 256);
            pending.append(pc);
        }

        auto takeUtf8 = [this](xcb_get_property_cookie_t cookie) -> QString {
            xcb_get_property_reply_t *r = xcb_get_property_reply(m_conn, cookie, nullptr);
            if (!r) return {};
            QString out;
            const int len = xcb_get_property_value_length(r);
            if (len > 0) {
                out = QString::fromUtf8(static_cast<const char *>(xcb_get_property_value(r)), len);
                const int nul = out.indexOf(QLatin1Char('\0'));
                if (nul >= 0) out.truncate(nul);
            }
            std::free(r);
            return out.trimmed();
        };

        m_windows.reserve(pending.size());
        for (const PendingCookies &pc : pending) {
            WindowMeta meta;
            meta.xid = pc.xid;
            if (atomPid != XCB_ATOM_NONE) {
                if (xcb_get_property_reply_t *r = xcb_get_property_reply(m_conn, pc.pid, nullptr)) {
                    if (r->format == 32 && xcb_get_property_value_length(r) >= static_cast<int>(sizeof(uint32_t))) {
                        meta.pid = *static_cast<const uint32_t *>(xcb_get_property_value(r));
                    }
                    std::free(r);
                }
            }
            if (xcb_get_property_reply_t *r = xcb_get_property_reply(m_conn, pc.wmClass, nullptr)) {
                const int len = xcb_get_property_value_length(r);
                if (len > 0) {
                    const QByteArray raw(static_cast<const char *>(xcb_get_property_value(r)), len);
                    const QList<QByteArray> parts = raw.split('\0');
                    if (!parts.isEmpty()) meta.wmInstance = QString::fromUtf8(parts.at(0)).trimmed();
                    if (parts.size() >= 2) meta.wmClass = QString::fromUtf8(parts.at(1)).trimmed();
                }
                std::free(r);
            }
            if (atomNetWmName != XCB_ATOM_NONE) meta.title = takeUtf8(pc.netName);
            const QString fallbackName = takeUtf8(pc.wmName);
            if (meta.title.isEmpty()) meta.title = fallbackName;
            if (atomGtkAppId != XCB_ATOM_NONE) meta.gtkAppId = takeUtf8(pc.gtkAppId);
            m_windows.append(meta);
        }
    }

    xcb_connection_t *m_conn = nullptr;
    xcb_atom_t m_atomNetWmIcon = XCB_ATOM_NONE;
    QList<WindowMeta> m_windows;
    bool m_loaded = false;
};
#endif // FLOATINGBALL_XCB
#endif // Q_OS_LINUX
#endif // !Q_OS_MACOS

} // namespace

#ifdef Q_OS_LINUX
class KWinBridgeReceiver final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "dev.floatingball.KWinBridge")
public:
    explicit KWinBridgeReceiver(std::function<void(const QString &)> cb,
                                std::function<QString()> summaryCb,
                                QObject *parent = nullptr)
        : QObject(parent), m_cb(std::move(cb)), m_summaryCb(std::move(summaryCb))
    {
    }
public slots:
    Q_SCRIPTABLE void publishWindows(const QString &json)
    {
        if (m_cb) m_cb(json);
    }
    Q_SCRIPTABLE QString liveWindowSummary() const
    {
        return m_summaryCb ? m_summaryCb() : QString();
    }
private:
    std::function<void(const QString &)> m_cb;
    std::function<QString()> m_summaryCb;
};
#endif

AppDockModel::AppDockModel(QObject *parent) : QObject(parent)
{
    loadPinned();
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        m_macObservers = AppDockMac::installWorkspaceObservers(this);
    }
#elif defined(Q_OS_LINUX)
    if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
        ensureLinuxIconThemeConfigured();
        initDesktopWatcher();
        QPointer<AppDockModel> self(this);
        QTimer::singleShot(180, this, [self] {
            if (self) self->initKWinBridge();
        });
    }
#endif
}

#ifdef Q_OS_LINUX
void AppDockModel::initDesktopWatcher()
{
    if (m_desktopWatcher) return;
    m_desktopWatcher = new QFileSystemWatcher(this);
    m_desktopWatchDebounce = new QTimer(this);
    m_desktopWatchDebounce->setSingleShot(true);
    m_desktopWatchDebounce->setInterval(250);
    connect(m_desktopWatchDebounce, &QTimer::timeout, this, [this] {
        refreshInstalledCatalog(true);
    });
    auto schedule = [this] {
        if (m_desktopWatchDebounce) m_desktopWatchDebounce->start();
    };
    connect(m_desktopWatcher, &QFileSystemWatcher::directoryChanged, this, schedule);
    connect(m_desktopWatcher, &QFileSystemWatcher::fileChanged, this, schedule);
    syncDesktopWatcherPaths();
}

void AppDockModel::syncDesktopWatcherPaths()
{
    if (!m_desktopWatcher) return;
    QStringList want;
    for (const QString &dirPath : linuxDesktopDirs()) {
        QFileInfo di(dirPath);
        if (!di.exists() || !di.isDir()) continue;
        // Watch mutable application directories directly; /nix/store dirs are
        // immutable and detected via canonicalFilePath() fingerprinting.
        if (!di.canonicalFilePath().startsWith(QLatin1String("/nix/store/"))) {
            want.append(dirPath);
        }
    }
    const QStringList existing = m_desktopWatcher->directories();
    QStringList toRemove;
    for (const QString &p : existing) {
        if (!want.contains(p)) toRemove.append(p);
    }
    if (!toRemove.isEmpty()) m_desktopWatcher->removePaths(toRemove);
    QStringList toAdd;
    for (const QString &p : want) {
        if (!existing.contains(p)) toAdd.append(p);
    }
    if (!toAdd.isEmpty()) m_desktopWatcher->addPaths(toAdd);
}
#endif

AppDockModel::~AppDockModel()
{
#ifdef Q_OS_MACOS
    if (m_macObservers) {
        AppDockMac::removeWorkspaceObservers(m_macObservers);
        m_macObservers = nullptr;
    }
#elif defined(Q_OS_LINUX)
    teardownKWinBridge();
#endif
}

#ifdef Q_OS_LINUX
void AppDockModel::processKWinWindowPayload(const QString &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    QJsonArray arr;
    bool activeFs = false;
    if (doc.isObject()) {
        const QJsonObject root = doc.object();
        arr = root.value(QStringLiteral("windows")).toArray();
        activeFs = root.value(QStringLiteral("activeFullscreen")).toBool();
    } else if (doc.isArray()) {
        arr = doc.array();
    } else {
        return;
    }

    if (m_activeFullscreen != activeFs) {
        m_activeFullscreen = activeFs;
        emit activeFullscreenChanged(activeFs);
    }

    QSet<QString> pinnedSet;
    for (const QString &t : m_pinnedTargets) pinnedSet.insert(normalizeTarget(t));

#ifdef FLOATINGBALL_XCB
    X11WindowIconSession x11Session;
#endif
    auto fetchCachedX11Icon = [&](const QString &winId,
                                  quint32 pid,
                                  int iconRev,
                                  const QString &desktopFile,
                                  const QString &resClass,
                                  const QString &caption) -> QIcon {
        auto it = m_x11WindowIconCache.find(winId);
        const bool cacheValid = (it != m_x11WindowIconCache.end() && it->attempted &&
                                 it->iconRev == iconRev &&
                                 (!it->icon.isNull() || it->caption == caption));
        if (cacheValid) return it->icon;

        QIcon icon;
        if (m_testX11IconProvider) {
            icon = m_testX11IconProvider(pid, desktopFile, resClass, caption);
        }
#ifdef FLOATINGBALL_XCB
        else {
            icon = x11Session.lookupIcon(pid, desktopFile, resClass, caption);
        }
#endif
        CachedX11WindowIcon rec;
        rec.iconRev = iconRev;
        rec.caption = caption;
        rec.icon = icon;
        rec.attempted = true;
        m_x11WindowIconCache.insert(winId, rec);
        return icon;
    };

    QList<DockAppEntry> live;
    QHash<QString, QString> iconSources;
    QSet<QString> seenWinIds;
    QString activatedKey;
    QString activatedName;
    QString activatedDesktop;
    for (const QJsonValue &val : arr) {
        const QJsonObject obj = val.toObject();
        const QString winId = obj.value(QStringLiteral("id")).toString();
        const QString desktopFile = obj.value(QStringLiteral("desktopFile")).toString();
        const QString resClass = obj.value(QStringLiteral("resourceClass")).toString();
        const QString caption = obj.value(QStringLiteral("caption")).toString();
        const quint32 pid = static_cast<quint32>(qMax(0.0, obj.value(QStringLiteral("pid")).toDouble()));
        const int iconRev = obj.value(QStringLiteral("iconRev")).toInt(0);
        const bool active = obj.value(QStringLiteral("active")).toBool();
        const bool minimized = obj.value(QStringLiteral("minimized")).toBool();
        const bool kwinAttention = obj.value(QStringLiteral("demandsAttention")).toBool();
        if (winId.isEmpty()) continue;
        seenWinIds.insert(winId);

        bool exactDesktopMatch = false;
        const DesktopFileInfo *matched = matchDesktopFile(desktopFile, resClass, &exactDesktopMatch);
        DockAppEntry entry;
        entry.windowId = winId;
        entry.caption = caption;
        entry.running = true;
        entry.active = active;
        entry.minimized = minimized;

        QIcon resolvedIcon;
        QString iconSource;
        if (matched) {
            entry.id = matched->id;
            entry.appKey = matched->id.toLower();
            entry.name = matched->name;
            entry.launchTarget = matched->desktopPath;
            entry.pinned = pinnedSet.contains(normalizeTarget(matched->desktopPath));
            if (exactDesktopMatch) {
                resolvedIcon = resolveLinuxIconOrNull(matched->iconName);
                if (!resolvedIcon.isNull()) {
                    iconSource = QStringLiteral("desktop");
                } else {
                    resolvedIcon = fetchCachedX11Icon(winId, pid, iconRev, desktopFile, resClass, caption);
                    if (!resolvedIcon.isNull()) iconSource = QStringLiteral("x11");
                }
            } else {
                // Non-exact/helper desktop match (e.g. VirtualBoxVM / VirtualBox Machine):
                // prefer live X11 _NET_WM_ICON (e.g. per-VM Windows/Linux OS icon) before
                // falling back to the parent app's .desktop icon.
                resolvedIcon = fetchCachedX11Icon(winId, pid, iconRev, desktopFile, resClass, caption);
                if (!resolvedIcon.isNull()) {
                    iconSource = QStringLiteral("x11");
                } else {
                    resolvedIcon = resolveLinuxIconOrNull(matched->iconName);
                    if (!resolvedIcon.isNull()) iconSource = QStringLiteral("desktop-fallback");
                }
            }
        } else {
            entry.id = !desktopFile.isEmpty() ? desktopFile : resClass;
            entry.appKey = (!resClass.isEmpty() ? resClass : entry.id).toLower();
            entry.name = !caption.isEmpty() ? caption : (!resClass.isEmpty() ? resClass : QStringLiteral("窗口"));
            if (entry.name.size() > 26) entry.name = entry.name.left(25) + QStringLiteral("…");
            entry.launchTarget = desktopFile;
            resolvedIcon = fetchCachedX11Icon(winId, pid, iconRev, desktopFile, resClass, caption);
            if (!resolvedIcon.isNull()) {
                iconSource = QStringLiteral("x11");
            } else {
                if (!desktopFile.isEmpty()) resolvedIcon = resolveLinuxIconOrNull(desktopFile);
                if (resolvedIcon.isNull() && !resClass.isEmpty())
                    resolvedIcon = resolveLinuxIconOrNull(resClass.toLower());
                if (!resolvedIcon.isNull()) iconSource = QStringLiteral("theme");
            }
        }
        if (resolvedIcon.isNull()) {
            resolvedIcon = FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
            iconSource = QStringLiteral("fallback");
        }
        entry.icon = resolvedIcon;
        iconSources.insert(winId, iconSource);

        if (active && !entry.appKey.isEmpty()) {
            m_notifiedAppKeys.remove(entry.appKey);
            activatedKey = entry.appKey;
            activatedName = entry.name;
            activatedDesktop = desktopFile.isEmpty() ? entry.id : desktopFile;
        }
        entry.demandsAttention = kwinAttention ||
            (!active && !entry.appKey.isEmpty() && m_notifiedAppKeys.contains(entry.appKey));
        // Keep stable creation order so window angles on the radial fan never jump on focus switches!
        live.append(entry);
    }

    for (auto it = m_x11WindowIconCache.begin(); it != m_x11WindowIconCache.end(); ) {
        if (!seenWinIds.contains(it.key())) it = m_x11WindowIconCache.erase(it);
        else ++it;
    }

    m_linuxRunningApps = live;
    m_linuxWindowIconSources = iconSources;
    if (!activatedKey.isEmpty() || !activatedName.isEmpty()) {
        emit windowActivated(activatedKey, activatedName, activatedDesktop);
    }
    emit appsChanged();
}

void AppDockModel::initKWinBridge()
{
    if (m_kwinAdaptor) return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    QPointer<AppDockModel> self(this);
    m_kwinAdaptor = new KWinBridgeReceiver([self](const QString &json) {
        if (!self) return;
        self->processKWinWindowPayload(json);
    }, [self]() -> QString {
        if (!self) return {};
        QStringList lines;
        for (const DockAppEntry &e : self->m_linuxRunningApps) {
            lines.append(QStringLiteral("%1 | caption=%2 | id=%3 | active=%4 | attn=%5 | icon=%6")
                             .arg(e.name, e.caption, e.id,
                                  e.active ? QStringLiteral("1") : QStringLiteral("0"),
                                  e.demandsAttention ? QStringLiteral("1") : QStringLiteral("0"),
                                  self->m_linuxWindowIconSources.value(e.windowId, QStringLiteral("unknown"))));
        }
        return QStringLiteral("count=%1 fullscreen=%2\n%3")
            .arg(self->m_linuxRunningApps.size())
            .arg(self->m_activeFullscreen ? 1 : 0)
            .arg(lines.join(QLatin1Char('\n')));
    }, this);

    bus.registerService(QStringLiteral("dev.floatingball.KWinBridge"));
    bus.registerObject(QStringLiteral("/Windows"), QStringLiteral("dev.floatingball.KWinBridge"),
                       m_kwinAdaptor, QDBusConnection::ExportScriptableSlots);

    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString base = runtimeDir.isEmpty() ? QDir::tempPath() : runtimeDir;
    m_kwinBridgeScriptPath = base + QStringLiteral("/floatingball-kwin-bridge.js");

    static const char *kBridgeScript = R"JS(
function fbHookWindow(w) {
    if (!w || w.__fbHooked) return;
    w.__fbHooked = true;
    if (w.captionChanged) w.captionChanged.connect(fbPublishWindows);
    if (w.minimizedChanged) w.minimizedChanged.connect(fbPublishWindows);
    if (w.demandsAttentionChanged) w.demandsAttentionChanged.connect(fbPublishWindows);
    if (w.fullScreenChanged) w.fullScreenChanged.connect(fbPublishWindows);
    if (w.iconChanged) {
        w.iconChanged.connect(function() {
            w.__fbIconRev = (w.__fbIconRev || 0) + 1;
            fbPublishWindows();
        });
    }
}
function fbPublishWindows() {
    var out = [];
    var wins = workspace.windowList();
    var active = workspace.activeWindow;
    var activeFs = !!(active && active.normalWindow && !active.skipTaskbar && active.fullScreen);
    for (var i = 0; i < wins.length; ++i) {
        var w = wins[i];
        if (!w || !w.normalWindow || w.skipTaskbar || w.specialWindow) continue;
        fbHookWindow(w);
        var cls = String(w.resourceClass || "");
        if (cls.toLowerCase().indexOf("floatingball") !== -1) continue;
        out.push({
            id: String(w.internalId),
            pid: Number(w.pid || 0),
            iconRev: Number(w.__fbIconRev || 0),
            desktopFile: String(w.desktopFileName || ""),
            resourceClass: cls,
            caption: String(w.caption || ""),
            active: (w === active),
            minimized: !!w.minimized,
            demandsAttention: !!w.demandsAttention
        });
    }
    callDBus("dev.floatingball.KWinBridge", "/Windows",
             "dev.floatingball.KWinBridge", "publishWindows",
             JSON.stringify({ activeFullscreen: activeFs, windows: out }));
}
workspace.windowAdded.connect(function(w) {
    if (w && w.normalWindow) fbHookWindow(w);
    fbPublishWindows();
});
workspace.windowRemoved.connect(fbPublishWindows);
workspace.windowActivated.connect(fbPublishWindows);
fbPublishWindows();
)JS";

    QFile f(m_kwinBridgeScriptPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    f.write(kBridgeScript);
    f.close();

    const QString pluginName = QStringLiteral("floatingball_window_bridge");
    auto unload = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
        QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
    unload.setArguments({pluginName});
    auto *uw = new QDBusPendingCallWatcher(bus.asyncCall(unload, 500), this);
    connect(uw, &QDBusPendingCallWatcher::finished, this, [this, uw, pluginName] {
        uw->deleteLater();
        auto b = QDBusConnection::sessionBus();
        auto load = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
            QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("loadScript"));
        load.setArguments({m_kwinBridgeScriptPath, pluginName});
        auto *w = new QDBusPendingCallWatcher(b.asyncCall(load, 600), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [w] {
            w->deleteLater();
            auto startMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("start"));
            QDBusConnection::sessionBus().asyncCall(startMsg, 400);
        });
    });
}

void AppDockModel::teardownKWinBridge()
{
    if (!m_kwinAdaptor) return;
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        auto unload = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
            QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
        unload.setArguments({QStringLiteral("floatingball_window_bridge")});
        bus.asyncCall(unload, 300);
        bus.unregisterObject(QStringLiteral("/Windows"));
        bus.unregisterService(QStringLiteral("dev.floatingball.KWinBridge"));
    }
    m_kwinAdaptor = nullptr;
}
#endif

void AppDockModel::loadPinned()
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    const bool initialized = s.value("dock/initialized", false).toBool();
    if (initialized) {
        const QStringList raw = s.value("dock/pinnedTargets").toStringList();
        m_pinnedTargets.clear();
        for (const QString &t : raw) {
            const QString norm = normalizeTarget(t);
            if (!norm.isEmpty() && !m_pinnedTargets.contains(norm))
                m_pinnedTargets.append(norm);
        }
        return;
    }
    importFromSystemDock();
}

void AppDockModel::savePinned() const
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue("dock/initialized", true);
    s.setValue("dock/pinnedTargets", m_pinnedTargets);
}

void AppDockModel::setPinnedTargets(const QStringList &targets)
{
    QStringList clean;
    for (const QString &t : targets) {
        const QString norm = normalizeTarget(t);
        if (!norm.isEmpty() && !clean.contains(norm))
            clean.append(norm);
    }
    m_pinnedTargets = clean;
    savePinned();
    emit appsChanged();
}

bool AppDockModel::isPinned(const QString &launchTarget) const
{
    return m_pinnedTargets.contains(normalizeTarget(launchTarget));
}

bool AppDockModel::togglePin(const QString &launchTarget)
{
    const QString norm = normalizeTarget(launchTarget);
    if (norm.isEmpty()) return false;
    bool nowPinned = false;
    if (m_pinnedTargets.contains(norm)) {
        m_pinnedTargets.removeAll(norm);
        nowPinned = false;
    } else {
        m_pinnedTargets.append(norm);
        nowPinned = true;
    }
    savePinned();
    emit appsChanged();
    return nowPinned;
}

int AppDockModel::importFromSystemDock()
{
    QStringList imported;
#ifdef Q_OS_MACOS
    imported = AppDockMac::systemDockPinnedPaths();
#else
    imported = defaultLinuxPinnedDesktops();
#endif
    QStringList clean;
    for (const QString &t : imported) {
        const QString norm = normalizeTarget(t);
        if (!norm.isEmpty() && !clean.contains(norm))
            clean.append(norm);
    }
    m_pinnedTargets = clean;
    savePinned();
    emit appsChanged();
    return m_pinnedTargets.size();
}

QList<DockAppEntry> AppDockModel::openWindows() const
{
    QList<DockAppEntry> raw;
    if (m_hasTestWindows) {
        raw = m_testWindows;
    } else {
#ifdef Q_OS_MACOS
        if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
            raw = m_macWindowCacheReady ? m_macRunningWindows : AppDockMac::openWindowsFast();
        }
#elif defined(Q_OS_LINUX)
        raw = m_linuxRunningApps;
#endif
    }

    if (raw.isEmpty()) return raw;

    // Cluster windows by appKey, sort app groups in fixed A->Z / Chinese Pinyin order
    // (preserving per-window creation order inside each app) for cross-restart muscle memory.
    QStringList appOrder;
    QHash<QString, QList<DockAppEntry>> byApp;
    for (const DockAppEntry &src : raw) {
        if (!src.running) continue;
        DockAppEntry e = src;
        if (e.appKey.isEmpty())
            e.appKey = (!e.id.isEmpty() ? e.id : (!e.launchTarget.isEmpty() ? displayNameForTarget(e.launchTarget) : e.name)).toLower();
        if (!e.active && m_notifiedAppKeys.contains(e.appKey)) e.demandsAttention = true;
        if (!byApp.contains(e.appKey)) appOrder.append(e.appKey);
        byApp[e.appKey].append(e);
    }

    QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    auto sortNameFor = [&byApp](const QString &key) -> QString {
        const auto it = byApp.constFind(key);
        if (it != byApp.constEnd() && !it->isEmpty()) {
            const QString nm = it->first().name.trimmed();
            if (!nm.isEmpty()) return nm;
        }
        return key;
    };
    std::sort(appOrder.begin(), appOrder.end(), [&](const QString &a, const QString &b) {
        const QString na = sortNameFor(a), nb = sortNameFor(b);
        const int ba = na.isEmpty() ? 2 : (na.at(0).unicode() < 128 ? 0 : 1);
        const int bb = nb.isEmpty() ? 2 : (nb.at(0).unicode() < 128 ? 0 : 1);
        if (ba != bb) return ba < bb;
        const int cmp = collator.compare(na, nb);
        return cmp != 0 ? (cmp < 0) : (a < b);
    });

    QList<DockAppEntry> clustered;
    clustered.reserve(raw.size());
    for (const QString &key : appOrder) clustered.append(byApp.value(key));
    return clustered;
}

void AppDockModel::notifyAppAttention(const QString &appName, const QString &desktopEntry)
{
    auto cleanKey = [](QString s) {
        s = s.trimmed().toLower();
        if (s.endsWith(QLatin1String(".desktop"))) s.chop(8);
        return s;
    };
    const QString k1 = cleanKey(desktopEntry);
    const QString k2 = cleanKey(appName);

    NotificationItem probe;
    probe.appName = appName;
    probe.desktopEntry = desktopEntry;

    bool matchedAny = false;
    auto tryMatchList = [&](QList<DockAppEntry> &list) {
        for (DockAppEntry &e : list) {
            const QString ek = cleanKey(e.appKey.isEmpty() ? e.id : e.appKey);
            const bool hit = SystemStatusMonitor::notificationMatchesApp(probe, ek, e.name, e.id);
            if (hit && !e.active) {
                e.demandsAttention = true;
                if (!ek.isEmpty()) m_notifiedAppKeys.insert(ek);
                matchedAny = true;
            }
        }
    };

    if (m_hasTestWindows) {
        tryMatchList(m_testWindows);
    }
#ifdef Q_OS_LINUX
    tryMatchList(m_linuxRunningApps);
#elif defined(Q_OS_MACOS)
    tryMatchList(m_macRunningWindows);
#endif
    if (!matchedAny) {
        if (!k1.isEmpty()) m_notifiedAppKeys.insert(k1);
        else if (!k2.isEmpty()) m_notifiedAppKeys.insert(k2);
    }
    emit appsChanged();
}

void AppDockModel::clearAttentionForApp(const DockAppEntry &entry)
{
    bool changed = false;
    const QString key = (entry.appKey.isEmpty() ? entry.id : entry.appKey).trimmed().toLower();
    if (!key.isEmpty() && m_notifiedAppKeys.remove(key)) changed = true;

    auto clearInList = [&](QList<DockAppEntry> &list) {
        for (DockAppEntry &e : list) {
            if ((!entry.windowId.isEmpty() && e.windowId == entry.windowId) ||
                (!key.isEmpty() && (e.appKey == key || e.id.toLower() == key))) {
                if (e.demandsAttention) {
                    e.demandsAttention = false;
                    changed = true;
                }
            }
        }
    };
    if (m_hasTestWindows) clearInList(m_testWindows);
#ifdef Q_OS_LINUX
    clearInList(m_linuxRunningApps);
#elif defined(Q_OS_MACOS)
    clearInList(m_macRunningWindows);
#endif
    if (changed) emit appsChanged();
}

void AppDockModel::clearAllAttention()
{
    m_notifiedAppKeys.clear();
    if (m_hasTestWindows) {
        for (DockAppEntry &e : m_testWindows) e.demandsAttention = false;
    }
#ifdef Q_OS_LINUX
    for (DockAppEntry &e : m_linuxRunningApps) e.demandsAttention = false;
#elif defined(Q_OS_MACOS)
    for (DockAppEntry &e : m_macRunningWindows) e.demandsAttention = false;
#endif
    emit appsChanged();
}

void AppDockModel::setOpenWindowsForTest(const QList<DockAppEntry> &windows)
{
    m_hasTestWindows = true;
    m_testWindows = windows;
    for (DockAppEntry &e : m_testWindows) {
        e.running = true;
        if (e.appKey.isEmpty()) e.appKey = (e.id.isEmpty() ? e.name : e.id).toLower();
    }
    emit appsChanged();
}

void AppDockModel::clearOpenWindowsForTest()
{
    m_hasTestWindows = false;
    m_testWindows.clear();
    emit appsChanged();
}

void AppDockModel::setActiveFullscreenForTest(bool fullscreen)
{
    if (m_activeFullscreen == fullscreen) return;
    m_activeFullscreen = fullscreen;
    emit activeFullscreenChanged(fullscreen);
}

void AppDockModel::setDesktopSearchDirsForTest(const QStringList &dirs)
{
#ifndef Q_OS_MACOS
    hasTestDesktopSearchDirs() = true;
    testDesktopSearchDirs() = dirs;
    linuxDesktopCatalogState().initialized = false;
    linuxDesktopCatalogState().fingerprint.clear();
    refreshInstalledCatalog(true);
#else
    Q_UNUSED(dirs);
#endif
}

void AppDockModel::clearDesktopSearchDirsForTest()
{
#ifndef Q_OS_MACOS
    hasTestDesktopSearchDirs() = false;
    testDesktopSearchDirs().clear();
    linuxDesktopCatalogState().initialized = false;
    linuxDesktopCatalogState().fingerprint.clear();
#endif
}

QIcon AppDockModel::decodeNetWmIcon(const QList<quint32> &cardinals)
{
    if (cardinals.isEmpty()) return {};
    return decodeNetWmIconData(reinterpret_cast<const uint32_t *>(cardinals.constData()),
                               static_cast<size_t>(cardinals.size()));
}

#ifdef Q_OS_LINUX
void AppDockModel::applyKWinWindowPayloadForTest(const QString &json)
{
    m_hasTestWindows = false;
    processKWinWindowPayload(json);
}

void AppDockModel::setX11WindowIconProviderForTest(X11WindowIconProvider provider)
{
    m_testX11IconProvider = std::move(provider);
    m_x11WindowIconCache.clear();
}

void AppDockModel::clearX11WindowIconProviderForTest()
{
    m_testX11IconProvider = nullptr;
    m_x11WindowIconCache.clear();
}
#endif

bool AppDockModel::refreshInstalledCatalog(bool force)
{
#ifdef Q_OS_MACOS
    const bool changed = AppDockMac::refreshInstalledCatalog(force);
#else
    const bool changed = refreshLinuxDesktopCatalog(force);
#ifdef Q_OS_LINUX
    if (m_desktopWatcher) syncDesktopWatcherPaths();
#endif
#endif
    if (changed) {
        emit catalogChanged();
        emit appsChanged();
    }
    return changed;
}

QList<DockAppEntry> AppDockModel::dockApps(int maxCount, bool includeInstalledOverflow,
                                           bool runningFirst) const
{
    QList<DockAppEntry> result;
    if (maxCount <= 0) return result;

#ifdef Q_OS_MACOS
    const QList<DockAppEntry> running = AppDockMac::runningApps();
    QHash<QString, DockAppEntry> runningByPath;
    QHash<QString, DockAppEntry> runningById;
    QSet<QString> pinnedSet;
    for (const QString &t : m_pinnedTargets) pinnedSet.insert(normalizeTarget(t));
    for (const DockAppEntry &r : running) {
        const QString norm = normalizeTarget(r.launchTarget);
        if (!norm.isEmpty()) runningByPath.insert(norm, r);
        if (!r.id.isEmpty()) runningById.insert(r.id, r);
    }

    QSet<QString> addedTargets;
    QSet<QString> addedIds;

    auto appendRunningApps = [&]() {
        QList<DockAppEntry> ordered;
        for (const DockAppEntry &r : running) {
            DockAppEntry e = r;
            const QString norm = normalizeTarget(e.launchTarget);
            e.pinned = !norm.isEmpty() && pinnedSet.contains(norm);
            if (e.active) ordered.prepend(e);
            else ordered.append(e);
        }
        for (const DockAppEntry &e : ordered) {
            if (result.size() >= maxCount) return;
            const QString norm = normalizeTarget(e.launchTarget);
            if ((!norm.isEmpty() && addedTargets.contains(norm)) ||
                (!e.id.isEmpty() && addedIds.contains(e.id)))
                continue;
            result.append(e);
            if (!norm.isEmpty()) addedTargets.insert(norm);
            if (!e.id.isEmpty()) addedIds.insert(e.id);
        }
    };

    auto appendPinnedApps = [&]() {
        for (const QString &target : m_pinnedTargets) {
            if (result.size() >= maxCount) return;
            const QString norm = normalizeTarget(target);
            if (norm.isEmpty() || addedTargets.contains(norm)) continue;
            if (runningByPath.contains(norm)) {
                DockAppEntry entry = runningByPath.value(norm);
                entry.pinned = true;
                if (!entry.id.isEmpty() && addedIds.contains(entry.id)) continue;
                result.append(entry);
                addedTargets.insert(norm);
                if (!entry.id.isEmpty()) addedIds.insert(entry.id);
            } else if (QFileInfo::exists(norm)) {
                DockAppEntry entry = AppDockMac::entryForPath(norm, true);
                if (!entry.name.isEmpty()) {
                    if (!entry.id.isEmpty() && addedIds.contains(entry.id)) continue;
                    if (!entry.id.isEmpty() && runningById.contains(entry.id)) {
                        const DockAppEntry live = runningById.value(entry.id);
                        entry.running = true;
                        entry.active = live.active;
                        if (entry.icon.isNull()) entry.icon = live.icon;
                    }
                    result.append(entry);
                    addedTargets.insert(norm);
                    if (!entry.id.isEmpty()) addedIds.insert(entry.id);
                }
            }
        }
    };

    if (runningFirst) {
        appendRunningApps();
        appendPinnedApps();
    } else {
        appendPinnedApps();
        appendRunningApps();
    }

    if (includeInstalledOverflow && result.size() < maxCount) {
        const QList<DockAppEntry> installed = AppDockMac::installedApps(maxCount + 16);
        for (const DockAppEntry &app : installed) {
            if (result.size() >= maxCount) break;
            const QString norm = normalizeTarget(app.launchTarget);
            if ((!norm.isEmpty() && addedTargets.contains(norm)) ||
                (!app.id.isEmpty() && addedIds.contains(app.id)))
                continue;
            result.append(app);
            if (!norm.isEmpty()) addedTargets.insert(norm);
            if (!app.id.isEmpty()) addedIds.insert(app.id);
        }
    }
#else
    QSet<QString> addedTargets;
    QSet<QString> addedWinIds;

    auto appendLiveWindows = [&]() {
#ifdef Q_OS_LINUX
        for (const DockAppEntry &e : m_linuxRunningApps) {
            if (result.size() >= maxCount) return;
            if (!e.windowId.isEmpty() && addedWinIds.contains(e.windowId)) continue;
            result.append(e);
            if (!e.windowId.isEmpty()) addedWinIds.insert(e.windowId);
            const QString norm = normalizeTarget(e.launchTarget);
            if (!norm.isEmpty()) addedTargets.insert(norm);
        }
#endif
    };

    auto appendPinnedDesktops = [&]() {
        for (const QString &target : m_pinnedTargets) {
            if (result.size() >= maxCount) return;
            const QString norm = normalizeTarget(target);
            if (norm.isEmpty() || addedTargets.contains(norm)) continue;
            if (norm.endsWith(QLatin1String(".desktop")) && !QFileInfo::exists(norm)) continue;
            DesktopFileInfo info;
            if (parseDesktopFile(norm, &info)) {
                DockAppEntry e;
                e.id = info.id;
                e.name = info.name;
                e.launchTarget = info.desktopPath;
                e.icon = resolveLinuxIcon(info.iconName);
                e.pinned = true;
                result.append(e);
                addedTargets.insert(norm);
            } else if (!norm.endsWith(QLatin1String(".desktop"))) {
                DockAppEntry e;
                e.id = norm;
                e.name = displayNameForTarget(norm);
                e.launchTarget = norm;
                e.icon = FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
                e.pinned = true;
                result.append(e);
                addedTargets.insert(norm);
            }
        }
    };

    if (runningFirst) {
        appendLiveWindows();
        appendPinnedDesktops();
    } else {
        appendPinnedDesktops();
        appendLiveWindows();
    }

    if (includeInstalledOverflow && result.size() < maxCount) {
        const QList<DesktopFileInfo> &all = cachedLinuxDesktopCatalog();
        for (const DesktopFileInfo &info : all) {
            if (result.size() >= maxCount) break;
            const QString norm = normalizeTarget(info.desktopPath);
            if (addedTargets.contains(norm)) continue;
            DockAppEntry e;
            e.id = info.id;
            e.name = info.name;
            e.launchTarget = info.desktopPath;
            e.icon = resolveLinuxIcon(info.iconName);
            e.pinned = false;
            result.append(e);
            addedTargets.insert(norm);
        }
    }
#endif

    return result;
}

QList<DockAppEntry> AppDockModel::installedApps(int maxCount) const
{
#ifdef Q_OS_MACOS
    return AppDockMac::installedApps(maxCount);
#else
    QList<DockAppEntry> list;
    const QList<DesktopFileInfo> &all = cachedLinuxDesktopCatalog(true);
    for (const DesktopFileInfo &info : all) {
        if (list.size() >= maxCount) break;
        DockAppEntry e;
        e.id = info.id;
        e.name = info.name;
        e.genericName = info.genericName;
        e.keywords = info.keywords;
        e.categories = info.categories;
        e.launchTarget = info.desktopPath;
        e.icon = resolveLinuxIcon(info.iconName);
        e.pinned = isPinned(info.desktopPath);
        list.append(e);
    }
    return list;
#endif
}

DesktopActions::Outcome AppDockModel::launchFresh(const DockAppEntry &entry) const
{
    DockAppEntry fresh = entry;
    fresh.running = false;
    fresh.windowId.clear();
    return activateOrLaunch(fresh);
}

#ifdef Q_OS_LINUX
QString AppDockModel::buildKWinWindowSwitchScript(const QString &windowId, bool allowMinimizeIfTopmost)
{
    const QString safeId = sanitizeKWinId(windowId);
    if (safeId.isEmpty()) return {};
    return QStringLiteral(
        "(function(){"
        "function curDesk(w){"
        "  if(typeof workspace.currentDesktopForScreen==='function'&&w.output){return workspace.currentDesktopForScreen(w.output);}"
        "  return workspace.currentDesktop;"
        "}"
        "function onDesk(w,d){"
        "  if(w.onAllDesktops) return true;"
        "  if(!d||!w.desktops||w.desktops.length===0) return false;"
        "  var did=String(d.id);"
        "  for(var j=0;j<w.desktops.length;++j){if(String(w.desktops[j].id)===did) return true;}"
        "  return false;"
        "}"
        "function isObscured(w,d){"
        "  var stack=workspace.stackingOrder||[];"
        "  var seen=false;"
        "  for(var k=0;k<stack.length;++k){"
        "    var o=stack[k];"
        "    if(o===w){seen=true;continue;}"
        "    if(!seen||!o||o.deleted||o.minimized||o.hidden) continue;"
        "    if(!o.normalWindow||o.skipTaskbar||o.specialWindow) continue;"
        "    if(w.output&&o.output&&o.output!==w.output) continue;"
        "    if(!onDesk(o,d)) continue;"
        "    return true;"
        "  }"
        "  return false;"
        "}"
        "function hasNormalLayerPeer(w,d){"
        "  var all=workspace.windowList();"
        "  for(var k=0;k<all.length;++k){"
        "    var o=all[k];"
        "    if(!o||o===w||o.deleted||o.minimized||o.hidden) continue;"
        "    if(!o.normalWindow||o.skipTaskbar||o.specialWindow) continue;"
        "    if(w.output&&o.output&&o.output!==w.output) continue;"
        "    if(!onDesk(o,d)) continue;"
        "    if(!o.keepBelow&&!o.keepAbove) return true;"
        "  }"
        "  return false;"
        "}"
        "var wins=workspace.windowList();"
        "for(var i=0;i<wins.length;++i){"
        "  var w=wins[i];"
        "  if(w&&String(w.internalId)==='%1'){"
        "    var curD=curDesk(w);"
        "    var onCurD=onDesk(w,curD);"
        "    var obscured=onCurD&&!w.minimized&&isObscured(w,curD);"
        "    if(%2&&w===workspace.activeWindow&&!w.minimized&&onCurD&&!obscured){"
        "      w.minimized=true;"
        "    }else{"
        "      if(!onCurD&&w.desktops&&w.desktops.length>0&&!w.onAllDesktops){"
        "        if(typeof workspace.setCurrentDesktopForScreen==='function'&&w.output){"
        "          workspace.setCurrentDesktopForScreen(w.output,w.desktops[0]);"
        "        }else{"
        "          workspace.currentDesktop=w.desktops[0];"
        "        }"
        "      }"
        "      if(w.minimized) w.minimized=false;"
        "      var targetD=curDesk(w);"
        "      if(w.keepBelow&&(isObscured(w,targetD)||hasNormalLayerPeer(w,targetD))){"
        "        w.keepBelow=false;"
        "      }"
        "      if(typeof workspace.raiseWindow==='function'){workspace.raiseWindow(w);}"
        "      workspace.activeWindow=w;"
        "    }"
        "    break;"
        "  }"
        "}"
        "})();")
        .arg(safeId, allowMinimizeIfTopmost ? QStringLiteral("true") : QStringLiteral("false"));
}
#endif

DesktopActions::Outcome AppDockModel::toggleOrActivate(const DockAppEntry &entry) const
{
#ifdef Q_OS_MACOS
    if (entry.running && entry.active && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockMac::minimizeWindow(entry, &out)) return out;
    }
    return AppDockMac::toggleOrActivate(entry);
#elif defined(Q_OS_LINUX)
    if (entry.running && !entry.windowId.isEmpty()) {
        const QString js = buildKWinWindowSwitchScript(entry.windowId, true);
        if (!js.isEmpty()) {
            runOneShotKWinScript(QStringLiteral("floatingball_toggle_win"), js);
            return {true, (entry.active ? QStringLiteral("✓ 已切换 ") : QStringLiteral("✓ 已切换到 ")) + entry.name};
        }
    }
    return activateOrLaunch(entry);
#else
    return activateOrLaunch(entry);
#endif
}

DesktopActions::Outcome AppDockModel::minimizeAllWindows() const
{
#ifdef Q_OS_MACOS
    return AppDockMac::minimizeAllWindows();
#elif defined(Q_OS_LINUX)
    const QString js = QStringLiteral(
        "(function(){"
        "var cur=workspace.currentDesktop;"
        "var wins=workspace.windowList();"
        "for(var i=0;i<wins.length;++i){"
        "  var w=wins[i];"
        "  if(!w||w.desktopWindow||w.dock||w.skipTaskbar||!w.minimizable) continue;"
        "  if(w.onAllDesktops||(w.desktops&&w.desktops.indexOf(cur)>=0)){"
        "    w.minimized=true;"
        "  }"
        "}"
        "})();");
    runOneShotKWinScript(QStringLiteral("floatingball_min_all"), js);
    return {true, QStringLiteral("✓ 已隐藏全部窗口，仅显示桌面")};
#else
    return DesktopActions::showDesktop();
#endif
}

DesktopActions::Outcome AppDockModel::activateOrLaunch(const DockAppEntry &entry) const
{
#ifdef Q_OS_MACOS
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockMac::activateWindow(entry, &out)) return out;
    }
    return AppDockMac::activateOrLaunch(entry);
#else
#ifdef Q_OS_LINUX
    if (entry.running && !entry.windowId.isEmpty()) {
        const QString js = buildKWinWindowSwitchScript(entry.windowId, false);
        if (!js.isEmpty()) {
            runOneShotKWinScript(QStringLiteral("floatingball_activate_win"), js);
            return {true, QStringLiteral("✓ 已切换到 ") + entry.name};
        }
    }
#endif
    if (entry.launchTarget.endsWith(QLatin1String(".desktop"))) {
        DesktopFileInfo info;
        if (parseDesktopFile(entry.launchTarget, &info)) {
            if (!QStandardPaths::findExecutable(QStringLiteral("gtk-launch")).isEmpty() &&
                DesktopActions::launchDetachedApp(QStringLiteral("gtk-launch"), {info.id}, info.id, info.workingDir)) {
                return {true, QStringLiteral("✓ 已启动 ") + entry.name};
            }
            const QStringList args = QProcess::splitCommand(info.execCmd);
            if (!args.isEmpty() &&
                DesktopActions::launchDetachedApp(args.first(), args.mid(1), info.id, info.workingDir)) {
                return {true, QStringLiteral("✓ 已启动 ") + entry.name};
            }
        }
    }
    const QStringList args = QProcess::splitCommand(entry.launchTarget);
    if (!args.isEmpty() && DesktopActions::launchDetachedApp(args.first(), args.mid(1), entry.id))
        return {true, QStringLiteral("✓ 已启动 ") + entry.name};
    return {false, QStringLiteral("无法启动 ") + entry.name};
#endif
}

bool AppDockModel::activateOrLaunchByHint(const QString &appName,
                                          const QString &desktopEntry,
                                          DesktopActions::Outcome *out) const
{
    NotificationItem probe;
    probe.appName = appName;
    probe.desktopEntry = desktopEntry;

    // 1. Prefer activating an already open window matching this notification's app
    const QList<DockAppEntry> open = openWindows();
    for (const DockAppEntry &w : open) {
        if (SystemStatusMonitor::notificationMatchesApp(probe, w.appKey, w.name, w.id)) {
            const auto res = activateOrLaunch(w);
            if (out) *out = res;
            return true;
        }
    }

#ifndef Q_OS_MACOS
    // 2. Otherwise try matching an installed .desktop entry
    const DesktopFileInfo *matched = matchDesktopFile(desktopEntry, appName);
    if (!matched) {
        for (const DesktopFileInfo &info : cachedLinuxDesktopCatalog()) {
            if (SystemStatusMonitor::notificationMatchesApp(probe, info.id, info.name, info.wmClass)) {
                matched = &info;
                break;
            }
        }
    }
    if (matched) {
        DockAppEntry e;
        e.id = matched->id;
        e.name = matched->name;
        e.launchTarget = matched->desktopPath;
        const auto res = activateOrLaunch(e);
        if (out) *out = res;
        return res.ok;
    }
#else
    if (!desktopEntry.trimmed().isEmpty() && AppDockMac::launchByBundleId(desktopEntry, out)) {
        return true;
    }
    const QList<DockAppEntry> inst = installedApps(160);
    for (const DockAppEntry &e : inst) {
        if (SystemStatusMonitor::notificationMatchesApp(probe, e.id, e.name, e.id)) {
            const auto res = activateOrLaunch(e);
            if (out) *out = res;
            return res.ok;
        }
    }
#endif
    return false;
}

DesktopActions::Outcome AppDockModel::quitApp(const DockAppEntry &entry)
{
    if (m_hasTestWindows) {
        for (int i = 0; i < m_testWindows.size(); ++i) {
            if ((!entry.windowId.isEmpty() && m_testWindows[i].windowId == entry.windowId) ||
                (entry.windowId.isEmpty() && m_testWindows[i].id == entry.id)) {
                const QString closedTitle = !m_testWindows[i].caption.isEmpty() ? m_testWindows[i].caption : m_testWindows[i].name;
                m_testWindows.removeAt(i);
                emit appsChanged();
                return {true, QStringLiteral("✓ 已关闭 ") + closedTitle};
            }
        }
        return {false, entry.name + QStringLiteral(" 当前未运行")};
    }
#ifdef Q_OS_MACOS
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockMac::closeWindow(entry, &out)) return out;
    }
    return AppDockMac::quitApp(entry);
#elif defined(Q_OS_LINUX)
    if (entry.running && !entry.windowId.isEmpty()) {
        const QString safeId = sanitizeKWinId(entry.windowId);
        if (!safeId.isEmpty()) {
            const QString js = QStringLiteral(
                "(function(){"
                "var wins=workspace.windowList();"
                "for(var i=0;i<wins.length;++i){"
                "  var w=wins[i];"
                "  if(w && String(w.internalId)==='%1'){w.closeWindow();break;}"
                "}"
                "})();").arg(safeId);
            runOneShotKWinScript(QStringLiteral("floatingball_close_win"), js);
            return {true, QStringLiteral("✓ 已关闭 ") + (!entry.caption.isEmpty() ? entry.caption : entry.name)};
        }
    }
    return {false, entry.name + QStringLiteral(" 当前未运行")};
#else
    Q_UNUSED(entry);
    return {false, QStringLiteral("当前平台暂不支持从悬浮环直接退出应用")};
#endif
}

QString AppDockModel::displayNameForTarget(const QString &launchTarget)
{
    const QString norm = normalizeTarget(launchTarget);
    QFileInfo fi(norm);
    QString base = fi.completeBaseName();
    if (base.isEmpty()) base = fi.fileName();
    if (base.isEmpty()) base = norm;
    return base;
}

#ifdef Q_OS_LINUX
#include "appdock.moc"
#endif
