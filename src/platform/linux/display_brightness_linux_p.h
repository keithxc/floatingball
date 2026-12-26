#pragma once

#include "display_brightness.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <algorithm>
#include <limits>

namespace LinuxBrightness {
// All filesystem names originate in bounded directory listings, never caller IDs.
inline QByteArray read(const QString &path, int limit = 4096)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray bytes = file.read(limit + 1);
    return bytes.size() > limit ? QByteArray() : bytes;
}
inline bool number(const QString &path, int &value)
{
    bool ok = false;
    const qlonglong n = read(path, 32).trimmed().toLongLong(&ok);
    if (!ok || n < 0 || n > std::numeric_limits<int>::max()) return false;
    value = int(n);
    return true;
}
inline QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
inline QByteArray edid(const QString &path)
{
    const QByteArray bytes = read(path + "/edid");
    if (bytes.size() < 128 || bytes.left(8) != QByteArray::fromHex("00ffffffffffff00")
        || bytes.size() != (1 + uchar(bytes[126])) * 128) return {};
    for (int block = 0; block < bytes.size(); block += 128) {
        unsigned sum = 0;
        for (int j = 0; j < 128; ++j) sum += uchar(bytes[block + j]);
        if (sum % 256) return {};
    }
    return bytes;
}
inline QString monitorName(const QByteArray &bytes)
{
    if (bytes.size() < 128) return {};
    for (int offset = 54; offset <= 108; offset += 18) {
        if (bytes.mid(offset, 4) != QByteArray::fromHex("000000fc")) continue;
        QString name = QString::fromLatin1(bytes.mid(offset + 5, 13)).trimmed();
        name.remove(QRegularExpression("[\\x00-\\x1f\\x7f]"));
        return name;
    }
    return {};
}
inline bool safeName(const QString &name)
{
    return QRegularExpression("^[A-Za-z0-9][A-Za-z0-9_.:-]{0,127}$").match(name).hasMatch();
}
inline bool sysPath(const QString &path)
{
    return path.startsWith("/sys/devices/") && !path.contains("/../");
}
inline int busNumber(const QString &connector)
{
    const QString target = QFileInfo(connector + "/ddc").canonicalFilePath();
    if (!sysPath(target)) return -1;
    const auto match = QRegularExpression("^i2c-([0-9]{1,5})$").match(QFileInfo(target).fileName());
    if (!match.hasMatch()) return -1;
    const int bus = match.captured(1).toInt();
    return bus <= 65535 ? bus : -1;
}
inline int percent(int value, int minimum, int maximum)
{
    return maximum > minimum
        ? qBound(0, int(qRound64(100.0 * (qint64(value) - minimum) / (qint64(maximum) - minimum))), 100) : 0;
}
inline int raw(int value, int minimum, int maximum)
{
    return int(minimum + qRound64(qBound(0, value, 100) * (qint64(maximum) - minimum) / 100.0));
}
struct BrightnessDevice {
    DisplayBrightnessInfo info;
    QString connector, path, controlPath;
    QByteArray identity;
    int bus = -1, minimum = 0, maximum = 0;
    bool solidEligible = false;
    enum Control { UnavailableControl, Sysfs, Ddc, Solid } control = UnavailableControl;
};
struct ScreenMetadata { QString name; bool primary; };
inline bool builtInPort(const QString &port)
{
    return port.startsWith("eDP-") || port.startsWith("LVDS-") || port.startsWith("DSI-");
}
inline QList<BrightnessDevice> inventory(const QList<ScreenMetadata> &screens)
{
    QList<BrightnessDevice> displays;
    QHash<QString, int> hashes;
    bool complete = true;
    const QDir drmDirectory("/sys/class/drm");
    bool solidComplete = drmDirectory.isReadable();
    const auto entries = drmDirectory.entryList(QDir::Dirs | QDir::System | QDir::NoDotAndDotDot);
    int examined = 0;
    for (const QString &entry : entries) {
        if (++examined > 256 || displays.size() >= 64) { complete = false; break; }
        if (!QRegularExpression("^card[0-9]{1,4}-[A-Za-z0-9-]{1,80}$").match(entry).hasMatch()) continue;
        const QString port = entry.mid(entry.indexOf('-') + 1);
        // Virtual DRM writeback connectors are compositor capture planes whose status is always "unknown".
        if (port.startsWith("Writeback-")) continue;
        const QString path = QFileInfo("/sys/class/drm/" + entry).canonicalFilePath();
        if (!sysPath(path)) { solidComplete = false; continue; }
        const QByteArray status = read(path + "/status", 32).trimmed();
        if (status != "connected" && status != "disconnected") solidComplete = false;
        if (status != "connected") continue;
        BrightnessDevice d;
        d.connector = entry;
        d.path = path;
        d.identity = edid(path);
        d.bus = busNumber(path);
        d.info.percent = 0;
        d.info.isBuiltIn = builtInPort(port);
        d.info.isPrimary = false;
        d.info.controllable = false;
        d.info.backend = "unsupported";
        d.info.id = d.identity.isEmpty() ? "drm:" + entry : "edid:" + digest(d.identity);
        hashes[d.info.id]++;
        d.info.name = monitorName(d.identity);
        if (d.info.name.isEmpty()) d.info.name = port;
        displays.append(d);
    }
    for (BrightnessDevice &d : displays) {
        if (hashes.value(d.info.id) > 1) d.info.id += ":connector:" + d.connector;
        const QString port = d.connector.mid(d.connector.indexOf('-') + 1);
        int portOwners = 0, screenMatches = 0;
        for (const BrightnessDevice &other : displays)
            if (other.connector.mid(other.connector.indexOf('-') + 1) == port) ++portOwners;
        for (const ScreenMetadata &screen : screens) {
            // Bare connector names are ambiguous across GPUs.
            if (screen.name != d.connector && (portOwners != 1 || screen.name != port)) continue;
            d.info.isPrimary = screen.primary;
            ++screenMatches;
        }
        if (screenMatches != 1) d.info.isPrimary = false;
    }
    struct Backlight {
        QString path, device;
        int minimum, maximum, current, match = -1, strength = 0;
        bool readable, writable;
    };
    QList<Backlight> controls;
    const QDir backlightDirectory("/sys/class/backlight");
    const QFileInfo backlightInfo("/sys/class/backlight");
    const bool backlightInspectable = backlightInfo.exists() ? backlightInfo.isDir() && backlightDirectory.isReadable()
        : !backlightInfo.isSymLink() && QDir("/sys/class").isReadable();
    solidComplete = solidComplete && backlightInspectable;
    const auto backlights = backlightDirectory.entryList(QDir::Dirs | QDir::System | QDir::NoDotAndDotDot);
    QSet<QString> seenBacklights;
    int count = 0;
    for (const QString &entry : backlights) {
        if (++count > 32) { complete = false; break; }
        if (!safeName(entry)) continue;
        const QString path = QFileInfo("/sys/class/backlight/" + entry).canonicalFilePath();
        int maximum = 0, minimum = 0, current = 0;
        if (!sysPath(path) || seenBacklights.contains(path)) continue;
        seenBacklights.insert(path);
        if (!number(path + "/max_brightness", maximum) || maximum <= 0) continue;
        if (QFileInfo::exists(path + "/min_brightness") && !number(path + "/min_brightness", minimum)) continue;
        if (minimum >= maximum) continue;
        const bool readable = number(path + "/brightness", current) && current >= minimum && current <= maximum;
        const bool writable = readable && QFileInfo(path + "/brightness").isWritable();
        controls.append({path, QFileInfo(path + "/device").canonicalFilePath(),
            minimum, maximum, current, -1, 0, readable, writable});
    }
    int internal = -1, internalCount = 0;
    for (int i = 0; i < displays.size(); ++i) {
        if (displays[i].info.isBuiltIn) { internal = i; ++internalCount; }
    }
    for (Backlight &b : controls) {
        // Prefer connector ancestry to a device shared by several connectors.
        // A parent device is useful only when it identifies exactly one panel.
        for (int strength : {3, 2}) {
            int matches = 0;
            for (int i = 0; i < displays.size(); ++i) {
                const BrightnessDevice &d = displays[i];
                if (d.path.isEmpty()) continue;
                const bool match = strength == 3 ? b.path.startsWith(d.path + '/')
                    : d.info.isBuiltIn && sysPath(b.device)
                        && (d.path == b.device || d.path.startsWith(b.device + '/'));
                if (match) { b.match = i; ++matches; }
            }
            if (matches == 1) { b.strength = strength; break; }
            b.match = -1;
            if (matches > 1) break;
        }
        // ACPI/GPU backlights commonly live outside the DRM connector tree.
        if (b.match < 0 && internalCount == 1 && controls.size() == 1) {
            b.match = internal;
            b.strength = 1;
        }
    }
    // No DRM internal panel: expose a sole backlight explicitly, before Qt's
    // fallback can duplicate it. Multiple Qt-only screens remain read-only.
    if (complete && internalCount == 0 && controls.size() == 1 && controls[0].match < 0
        && (!displays.isEmpty() || screens.size() <= 1)) {
        BrightnessDevice d;
        d.info.id = "backlight:" + QFileInfo(controls[0].path).fileName();
        d.info.name = QFileInfo(controls[0].path).fileName();
        d.info.isBuiltIn = true;
        d.info.isPrimary = false;
        d.info.controllable = false;
        d.info.percent = 0;
        d.info.backend = "unsupported";
        controls[0].match = displays.size();
        controls[0].strength = 1;
        displays.append(d);
    }
    for (int i = 0; complete && i < displays.size(); ++i) {
        int strongest = 0, matches = 0;
        const Backlight *selected = nullptr;
        for (const Backlight &b : controls) {
            if (b.match != i || b.strength < strongest) continue;
            if (b.strength > strongest) { strongest = b.strength; matches = 0; }
            ++matches;
            selected = &b;
        }
        if (matches != 1) continue; // Never choose an arbitrary writable control.
        const Backlight &b = *selected;
        BrightnessDevice &d = displays[i];
        d.controlPath = b.path;
        d.minimum = b.minimum;
        d.maximum = b.maximum;
        d.control = BrightnessDevice::Sysfs;
        d.solidEligible = solidComplete && internalCount == 1 && backlights.size() == 1
            && controls.size() == 1 && d.info.isBuiltIn && b.readable
            && !d.path.isEmpty();
        d.info.percent = b.readable ? percent(b.current, b.minimum, b.maximum) : 0;
        d.info.controllable = b.writable && (d.info.isBuiltIn || !d.identity.isEmpty());
        d.info.backend = d.info.controllable ? "sysfs" : "sysfs-read-only";
    }
    // Solid can own the only physical panel without exposing any sysfs control.
    // Count raw entries so an unreadable or invalid control cannot disappear.
    if (complete && solidComplete && displays.size() == 1 && screens.size() <= 1
        && backlights.isEmpty() && displays.first().info.isBuiltIn && !displays.first().path.isEmpty())
        displays.first().solidEligible = true;
    // Use Qt only without a physical DRM/sysfs inventory. Wayland names can be
    // aliases; duplicate names get explicit IDs and remain read-only.
    if (displays.isEmpty()) {
        QHash<QString, int> names, counts;
        for (const ScreenMetadata &screen : screens) ++counts[screen.name];
        for (const ScreenMetadata &screen : screens) {
            if (displays.size() >= 64) break;
            BrightnessDevice d;
            d.info.id = "screen:" + digest(screen.name.toUtf8());
            if (counts.value(screen.name) > 1) d.info.id += ":instance:" + QString::number(++names[screen.name]);
            d.info.name = screen.name;
            d.info.isPrimary = screen.primary;
            d.info.isBuiltIn = builtInPort(screen.name);
            d.info.percent = 0;
            d.info.controllable = false;
            d.info.backend = "unsupported";
            displays.append(d);
        }
    }
    return displays;
}
inline bool sameDdc(const BrightnessDevice &d)
{
    if (d.bus < 0 || d.identity.isEmpty() || !sysPath(d.path)
        || QFileInfo("/sys/class/drm/" + d.connector).canonicalFilePath() != d.path
        || read(d.path + "/status", 32).trimmed() != "connected"
        || edid(d.path) != d.identity || busNumber(d.path) != d.bus) return false;
    int owners = 0;
    int examined = 0;
    for (const QString &entry : QDir("/sys/class/drm").entryList(QDir::Dirs | QDir::System | QDir::NoDotAndDotDot)) {
        if (++examined > 256) return false;
        if (!QRegularExpression("^card[0-9]{1,4}-[A-Za-z0-9-]{1,80}$").match(entry).hasMatch()) continue;
        const QString path = QFileInfo("/sys/class/drm/" + entry).canonicalFilePath();
        if (sysPath(path) && read(path + "/status", 32).trimmed() == "connected"
            && busNumber(path) == d.bus) ++owners;
    }
    return owners == 1;
}
inline bool sameSysfs(const BrightnessDevice &d, const QList<ScreenMetadata> &screens)
{
    // Re-evaluate uniqueness after hotplug, including newly appeared controls.
    for (const BrightnessDevice &fresh : inventory(screens)) {
        if (fresh.info.id == d.info.id && fresh.info.controllable
            && fresh.control == BrightnessDevice::Sysfs && fresh.path == d.path
            && fresh.identity == d.identity && fresh.controlPath == d.controlPath
            && fresh.minimum == d.minimum && fresh.maximum == d.maximum) return true;
    }
    return false;
}
inline QHash<int, QString> detectedBuses(const QByteArray &bytes)
{
    QHash<int, QString> found;
    QSet<int> duplicate;
    bool valid = false;
    int bus = -1;
    QString connector;
    int lines = 0;
    const auto flush = [&] {
        if (!valid || bus < 0 || bus > 65535) return;
        if (found.contains(bus)) duplicate.insert(bus);
        found.insert(bus, connector);
    };
    for (const QString &line : QString::fromUtf8(bytes).split('\n')) {
        if (++lines > 2048) return {};
        const QString s = line.trimmed();
        if (s.startsWith("Display ") || s.startsWith("Invalid display") || s.startsWith("Phantom display")) {
            flush();
            valid = QRegularExpression("^Display [0-9]+$").match(s).hasMatch();
            bus = -1;
            connector.clear();
        }
        auto match = QRegularExpression("^I2C bus:\\s*/dev/i2c-([0-9]{1,5})$").match(s);
        if (match.hasMatch()) bus = match.captured(1).toInt();
        match = QRegularExpression("^DRM connector:\\s*(?:/sys/class/drm/)?(card[0-9]+-[A-Za-z0-9-]+)$").match(s);
        if (s.startsWith("DRM connector:")) connector = match.hasMatch() ? match.captured(1) : "!invalid";
    }
    flush();
    for (int n : duplicate) found.remove(n);
    return found;
}
inline bool vcp(const QByteArray &bytes, int &value, int &maximum)
{
    const auto match = QRegularExpression("^VCP 10 C ([0-9]{1,5}) ([0-9]{1,5})$")
        .match(QString::fromLatin1(bytes).trimmed());
    if (!match.hasMatch()) return false;
    value = match.captured(1).toInt();
    maximum = match.captured(2).toInt();
    return maximum > 0 && maximum <= 65535 && value <= maximum;
}
} // namespace LinuxBrightness
