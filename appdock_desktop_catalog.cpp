#include "appdock_desktop_p.h"
#include "appdock_icons_p.h"
#include "appdock_targets_p.h"

#ifndef Q_OS_MACOS
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

namespace AppDockDesktop {
using AppDockIcons::clearLinuxIconCache;
using AppDockIcons::ensureLinuxIconThemeConfigured;
using AppDockInternal::normalizeTarget;

static QString stripExecFieldCodes(QString exec)
{
    static const QStringList codes{
        QStringLiteral("%f"), QStringLiteral("%F"),
        QStringLiteral("%u"), QStringLiteral("%U"),
        QStringLiteral("%i"), QStringLiteral("%c"), QStringLiteral("%k")
    };
    for (const QString &code : codes) exec.remove(code);
    return exec.simplified();
}

bool parseDesktopFile(const QString &path, DesktopFileInfo *out, bool *explicitlyHiddenOut)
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
static QStringList &testDesktopSearchDirs()
{
    static QStringList dirs;
    return dirs;
}

static bool &hasTestDesktopSearchDirs()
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
static QString linuxDesktopCatalogFingerprint()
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

static QList<DesktopFileInfo> scanLinuxDesktopFiles(int maxCount)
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

static LinuxDesktopCatalogState &linuxDesktopCatalogState()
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
    clearLinuxIconCache();
    ensureLinuxIconThemeConfigured(true);
    return true;
}

const QList<DesktopFileInfo> &cachedLinuxDesktopCatalog(bool forceCheck)
{
    refreshLinuxDesktopCatalog(forceCheck);
    return linuxDesktopCatalogState().catalog;
}

const DesktopFileInfo *matchDesktopFile(const QString &desktopFileName,
                                        const QString &resourceClass,
                                        bool *exactMatchOut)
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


void setSearchDirsForTest(const QStringList &dirs)
{
    hasTestDesktopSearchDirs() = true;
    testDesktopSearchDirs() = dirs;
    linuxDesktopCatalogState().initialized = false;
    linuxDesktopCatalogState().fingerprint.clear();
}

void clearSearchDirsForTest()
{
    hasTestDesktopSearchDirs() = false;
    testDesktopSearchDirs().clear();
    linuxDesktopCatalogState().initialized = false;
    linuxDesktopCatalogState().fingerprint.clear();
}

} // namespace AppDockDesktop
#endif
