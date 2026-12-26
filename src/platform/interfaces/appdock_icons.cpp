#include "appdock.h"
#include "appdock_icons_p.h"
#include "uiicons.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QPair>
#include <QPixmap>

namespace AppDockIcons {

QIcon decodeNetWmIconData(const uint32_t *data, size_t count)
{
    if (!data || count < 3 || count > 1024 * 1024) return {};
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
        if (img.isNull()) return {};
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
void ensureLinuxIconThemeConfigured(bool forceRefresh)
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

static QHash<QString, QIcon> &linuxIconCache()
{
    static QHash<QString, QIcon> cache;
    return cache;
}

void clearLinuxIconCache()
{
    linuxIconCache().clear();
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
            QDir::homePath() + QStringLiteral("/.nix-profile/share/icons"),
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
        static const QStringList exts{QStringLiteral(".svg"), QStringLiteral(".svgz"), QStringLiteral(".png"), QStringLiteral(".xpm")};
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
    return FloatingIcons::make(FloatingIcons::Overview, QColor("#cbd5e1"), 32);
}
#endif

} // namespace AppDockIcons

QIcon AppDockModel::decodeNetWmIcon(const QList<quint32> &cardinals)
{
    if (cardinals.isEmpty()) return {};
    return AppDockIcons::decodeNetWmIconData(reinterpret_cast<const uint32_t *>(cardinals.constData()),
                               static_cast<size_t>(cardinals.size()));
}
