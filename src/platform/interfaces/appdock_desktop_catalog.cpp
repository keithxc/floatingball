#include "appcatalog_backend.h"
#include "appdock_desktop_p.h"
#include "appdock_icons_p.h"
#include "appdock_targets_p.h"
#ifdef Q_OS_WIN
#include "appdock_win_p.h"
#endif

#ifndef Q_OS_MACOS
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QDirIterator>
#include <QCryptographicHash>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace AppDockDesktop {
using AppDockIcons::clearLinuxIconCache;
using AppDockIcons::ensureLinuxIconThemeConfigured;
using AppDockInternal::normalizeTarget;

static QString stripInlineExecFieldCodes(const QString &token, const QString &displayName)
{
    QString out;
    out.reserve(token.size());
    for (int i = 0; i < token.size(); ++i) {
        if (token.at(i) == QLatin1Char('%') && i + 1 < token.size()) {
            const QChar code = token.at(++i);
            if (code == QLatin1Char('%')) {
                out.append(QLatin1Char('%'));
            } else if (code == QLatin1Char('c')) {
                out.append(displayName);
            } else if (code == QLatin1Char('f') || code == QLatin1Char('F') ||
                       code == QLatin1Char('u') || code == QLatin1Char('U') ||
                       code == QLatin1Char('i') || code == QLatin1Char('k') ||
                       code == QLatin1Char('d') || code == QLatin1Char('D') ||
                       code == QLatin1Char('n') || code == QLatin1Char('N') ||
                       code == QLatin1Char('v') || code == QLatin1Char('m')) {
                // Omit file/URL/icon/desktop-file field codes when launching without arguments.
            } else {
                out.append(QLatin1Char('%'));
                out.append(code);
            }
        } else {
            out.append(token.at(i));
        }
    }
    return out;
}

static QStringList expandExecArgs(const QString &exec, const QString &displayName)
{
    const QStringList raw = QProcess::splitCommand(exec);
    QStringList args;
    args.reserve(raw.size());
    for (const QString &tok : raw) {
        if (tok == QLatin1String("%f") || tok == QLatin1String("%F") ||
            tok == QLatin1String("%u") || tok == QLatin1String("%U") ||
            tok == QLatin1String("%i") || tok == QLatin1String("%k") ||
            tok == QLatin1String("%d") || tok == QLatin1String("%D") ||
            tok == QLatin1String("%n") || tok == QLatin1String("%N") ||
            tok == QLatin1String("%v") || tok == QLatin1String("%m")) {
            continue;
        }
        if (tok == QLatin1String("%c")) {
            if (!displayName.isEmpty()) {
                args.append(displayName);
            } else if (!args.isEmpty() &&
                       (args.last() == QLatin1String("-qwindowtitle") ||
                        args.last() == QLatin1String("-caption"))) {
                args.removeLast();
            }
            continue;
        }
        const QString expanded = stripInlineExecFieldCodes(tok, displayName);
        if (!expanded.isEmpty()) args.append(expanded);
    }
    return args;
}

// Desktop Entry Specification: the message locale is lang_COUNTRY.ENCODING@modifier.
// Encoding is ignored. A country-only match takes precedence over a modifier-only one.
static QString desktopMessageLocale()
{
    for (const char *variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const QString value = qEnvironmentVariable(variable);
        if (!value.isEmpty()) return value;
    }
    return QLocale().name();
}

static QStringList desktopLocaleKeys()
{
    const QString locale = desktopMessageLocale();
    const QString region = locale.section(QLatin1Char('@'), 0, 0).section(QLatin1Char('.'), 0, 0);
    const QString language = region.section(QLatin1Char('_'), 0, 0);
    if (language.isEmpty() || language == QLatin1String("C") || language == QLatin1String("POSIX"))
        return {};
    const QString modifier = locale.section(QLatin1Char('@'), 1);
    QStringList keys;
    if (!modifier.isEmpty()) keys.append(region + QLatin1Char('@') + modifier);
    keys.append(region);
    if (!modifier.isEmpty()) keys.append(language + QLatin1Char('@') + modifier);
    keys.append(language);
    keys.removeDuplicates();
    return keys;
}

static QStringList currentDesktopEnvs()
{
    const QString raw = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    QStringList out;
    for (const QString &part : raw.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
        const QString clean = part.trimmed().toLower();
        if (!clean.isEmpty() && !out.contains(clean)) out.append(clean);
    }
    return out;
}

bool parseDesktopFile(const QString &path, DesktopFileInfo *out, bool *explicitlyHiddenOut)
{
    if (explicitlyHiddenOut) *explicitlyHiddenOut = false;
    if (!out) return false;
    QFile f(path);
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { ::close(fd); return false; }
    if (!f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) { ::close(fd); return false; }
#else
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly)) return false;
#endif
    constexpr qint64 maxBytes = 256 * 1024;
    constexpr qint64 maxLine = 16 * 1024;
    if (f.size() > maxBytes) return false;
    qint64 consumed = 0;
    bool inDesktopEntry = false;
    bool noDisplay = false;
    bool hidden = false;
    QString type;
    QHash<QString, QString> labels;
    QString categoriesRaw;
    QString exec;
    QString workingDir;
    QString icon;
    QString wmClass;
    QString onlyShowIn;
    QString notShowIn;

    while (!f.atEnd()) {
        const QByteArray raw = f.readLine(maxLine + 2);
        consumed += raw.size();
        if (raw.isEmpty() || raw.size() > maxLine || consumed > maxBytes || f.error() != QFileDevice::NoError) return false;
        const QString line = QString::fromUtf8(raw).trimmed();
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
        else if (key == QLatin1String("OnlyShowIn")) onlyShowIn = val;
        else if (key == QLatin1String("NotShowIn")) notShowIn = val;
        else if (key == QLatin1String("Name") || key.startsWith(QLatin1String("Name[")) ||
                 key == QLatin1String("GenericName") || key.startsWith(QLatin1String("GenericName[")) ||
                 key == QLatin1String("Keywords") || key.startsWith(QLatin1String("Keywords[")))
            labels.insert(key, val);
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
    const QStringList desktops = currentDesktopEnvs();
    if (!desktops.isEmpty() && (!onlyShowIn.isEmpty() || !notShowIn.isEmpty())) {
        auto matchesDesktop = [&](const QString &listRaw) {
            for (const QString &item : listRaw.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                if (desktops.contains(item.trimmed().toLower())) return true;
            }
            return false;
        };
        if (!notShowIn.isEmpty() && matchesDesktop(notShowIn)) {
            if (explicitlyHiddenOut) *explicitlyHiddenOut = true;
            return false;
        }
        if (!onlyShowIn.isEmpty() && !matchesDesktop(onlyShowIn)) {
            if (explicitlyHiddenOut) *explicitlyHiddenOut = true;
            return false;
        }
    }
    if (type != QLatin1String("Application") || exec.isEmpty())
        return false;
    const QStringList locales = desktopLocaleKeys();
    const auto localized = [&](const QString &key) {
        for (const QString &locale : locales) {
            const auto found = labels.constFind(key + QLatin1Char('[') + locale + QLatin1Char(']'));
            if (found != labels.cend() && !found.value().isEmpty()) return found.value();
        }
        return labels.value(key);
    };
    const QString displayName = localized(QStringLiteral("Name"));
    if (displayName.isEmpty()) return false;
    if (displayName.compare(QStringLiteral("FloatingBall"), Qt::CaseInsensitive) == 0)
        return false;

    out->id = QFileInfo(path).completeBaseName();
    out->name = displayName;
    out->genericName = localized(QStringLiteral("GenericName"));
    QStringList kwParts{labels.value(QStringLiteral("Name")), labels.value(QStringLiteral("GenericName")),
                        out->genericName, labels.value(QStringLiteral("Keywords")), localized(QStringLiteral("Keywords"))};
    kwParts.removeAll(displayName);
    kwParts.removeAll(QString());
    kwParts.removeDuplicates();
    out->keywords = kwParts.join(QLatin1Char(' '));
    out->categories = categoriesRaw.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    out->execArgs = expandExecArgs(exec, displayName);
    if (out->execArgs.isEmpty()) return false;
    out->execCmd = out->execArgs.join(QLatin1Char(' '));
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
static QString linuxDesktopCatalogFingerprint(bool *complete)
{
    *complete = true;
    QCryptographicHash hash(QCryptographicHash::Blake2b_256);
    hash.addData(desktopMessageLocale().toUtf8());
    hash.addData(qEnvironmentVariable("XDG_CURRENT_DESKTOP").toUtf8());
    QElapsedTimer deadline;
    deadline.start();
    int visited = 0;
    for (const QString &dirPath : linuxDesktopDirs()) {
        QFileInfo di(dirPath);
        hash.addData((dirPath + QLatin1Char('|') + di.canonicalFilePath() +
                      QString::number(di.lastModified().toMSecsSinceEpoch())).toUtf8());
        if (di.canonicalFilePath().startsWith(QLatin1String("/nix/store/"))) continue;
        QDirIterator it(dirPath, QDir::AllEntries | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            if (++visited > 4096 || deadline.elapsed() > 300) { *complete = false; return {}; }
            it.next();
            if (!it.fileName().endsWith(QLatin1String(".desktop"))) continue;
            const QFileInfo fi = it.fileInfo();
            hash.addData((fi.fileName() + QLatin1Char('|') + fi.canonicalFilePath() +
                          QStringLiteral("|%1|%2\n").arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch())).toUtf8());
        }
    }
    return QString::fromLatin1(hash.result().toHex());
}

static QList<DesktopFileInfo> scanLinuxDesktopFiles(int maxCount, bool *complete)
{
    *complete = true;
    QList<DesktopFileInfo> results;
    QSet<QString> seenNames;
    QElapsedTimer deadline;
    deadline.start();
    int visited = 0;
    qint64 bytes = 0;
    for (const QString &dirPath : linuxDesktopDirs()) {
        QDirIterator it(dirPath, QDir::AllEntries | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            if (++visited > 4096 || results.size() >= maxCount || deadline.elapsed() > 300) {
                *complete = false;
                return results;
            }
            it.next();
            if (!it.fileName().endsWith(QLatin1String(".desktop"))) continue;
            const QFileInfo fi = it.fileInfo();
            if (!fi.isFile()) continue;
            bytes += qMin<qint64>(qMax<qint64>(0, fi.size()), 256 * 1024);
            if (bytes > 16 * 1024 * 1024) { *complete = false; return results; }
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
    if (!forceCheck && st.lastCheck.isValid() && st.lastCheck.elapsed() < 1500) {
        return false;
    }
    bool fingerprintComplete = false;
    const QString fp = linuxDesktopCatalogFingerprint(&fingerprintComplete);
    st.lastCheck.restart();
    if (fingerprintComplete && st.initialized && fp == st.fingerprint) {
        return false;
    }
    bool scanComplete = false;
    st.catalog = scanLinuxDesktopFiles(1024, &scanComplete);
    st.fingerprint = fp;
    st.initialized = fingerprintComplete && scanComplete;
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
        QString execFirst = !info.execArgs.isEmpty()
                                ? info.execArgs.first()
                                : info.execCmd.trimmed().section(QLatin1Char(' '), 0, 0);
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
    linuxDesktopCatalogState().lastCheck.invalidate();
    linuxDesktopCatalogState().initialized = false;
    linuxDesktopCatalogState().fingerprint.clear();
}

void clearSearchDirsForTest()
{
    hasTestDesktopSearchDirs() = false;
    testDesktopSearchDirs().clear();
    linuxDesktopCatalogState().lastCheck.invalidate();
    linuxDesktopCatalogState().initialized = false;
    linuxDesktopCatalogState().fingerprint.clear();
}

bool hasTestSearchDirs()
{
    return hasTestDesktopSearchDirs();
}

} // namespace AppDockDesktop

namespace AppCatalogBackend {

namespace {
RawCatalogEntry toRawEntry(const AppDockDesktop::DesktopFileInfo &info)
{
    RawCatalogEntry raw;
    raw.entry.id = info.id;
    raw.entry.name = info.name;
    raw.entry.genericName = info.genericName;
    raw.entry.keywords = info.keywords;
    raw.entry.categories = info.categories;
    raw.entry.launchTarget = info.desktopPath;
    raw.entry.icon = AppDockIcons::resolveLinuxIcon(info.iconName);
    const QString canon = QFileInfo(info.desktopPath).canonicalFilePath();
    raw.canonicalTarget = canon.isEmpty() ? info.desktopPath : canon;
    raw.dedupKey = info.name.trimmed().toLower() + QLatin1Char('\0') + info.execCmd.trimmed().toLower();
    return raw;
}
} // namespace

bool refreshCatalog(bool forceCheck)
{
#ifdef Q_OS_WIN
    if (!AppDockDesktop::hasTestSearchDirs())
        return AppDockWin::refreshCatalog(forceCheck);
#endif
    return AppDockDesktop::refreshLinuxDesktopCatalog(forceCheck);
}

QList<RawCatalogEntry> rawInstalledApps(int maxCount)
{
#ifdef Q_OS_WIN
    if (!AppDockDesktop::hasTestSearchDirs())
        return AppDockWin::rawInstalledApps(maxCount);
#endif
    QList<RawCatalogEntry> result;
    if (maxCount <= 0) return result;
    const QList<AppDockDesktop::DesktopFileInfo> &all = AppDockDesktop::cachedLinuxDesktopCatalog(true);
    result.reserve(qMin(maxCount, int(all.size())));
    for (const AppDockDesktop::DesktopFileInfo &info : all) {
        if (result.size() >= maxCount) break;
        result.append(toRawEntry(info));
    }
    return result;
}

std::optional<RawCatalogEntry> resolvePinnedTarget(const QString &launchTarget)
{
#ifdef Q_OS_WIN
    if (!AppDockDesktop::hasTestSearchDirs())
        return AppDockWin::resolvePinnedTarget(launchTarget);
#endif
    if (!launchTarget.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive) || !QFileInfo::exists(launchTarget))
        return std::nullopt;
    AppDockDesktop::DesktopFileInfo info;
    if (!AppDockDesktop::parseDesktopFile(launchTarget, &info)) return std::nullopt;
    return toRawEntry(info);
}

QStringList systemDefaultPinnedTargets()
{
#ifdef Q_OS_WIN
    if (!AppDockDesktop::hasTestSearchDirs())
        return AppDockWin::systemDefaultPinnedTargets();
#endif
    return AppDockDesktop::defaultLinuxPinnedDesktops();
}

QString targetAliasKey(const QString &)
{
    return {};
}

} // namespace AppCatalogBackend
#endif
