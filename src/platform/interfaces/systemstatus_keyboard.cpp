#include "systemstatus.h"

#include <QGuiApplication>
#include <QTimer>

#ifdef Q_OS_LINUX
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSocketNotifier>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

bool SystemStatusMonitor::isKeyboardKeyCode(quint16 code)
{
    // Standard keyboard key codes live in [1, BTN_MISC=0x100) (Esc, letters, digits,
    // Ctrl/Shift/Alt/Meta/CapsLock, F-keys, arrows, Space/Enter, IME keys) plus
    // extended keys >= KEY_OK (0x160) excluding mouse/touch/gamepad buttons in
    // [0x100, 0x160) and [BTN_TRIGGER_HAPPY=0x2c0, 0x2ff].
    if (code == 0) return false;
    if (code >= 0x100 && code < 0x160) return false;
    if (code >= 0x2c0 && code <= 0x2ff) return false;
    return true;
}

void SystemStatusMonitor::notifyKeyboardActivity()
{
    if (m_snapshot.inputPresent && !m_snapshot.inputLabel.isEmpty()) {
        emit inputMethodActivity(m_snapshot.inputLabel);
    }
#ifdef Q_OS_LINUX
    if (m_enabled && QGuiApplication::platformName() != QStringLiteral("offscreen")) {
        if (m_imeKeySyncTimer && !m_imeKeySyncTimer->isActive()) {
            m_imeKeySyncTimer->start(50);
        }
    }
#endif
}

#ifdef Q_OS_LINUX
namespace {
bool isEvdevKeyboard(int fd)
{
    auto hasBit = [](const unsigned char *bits, size_t len, unsigned code) {
        return (code / 8) < len && ((bits[code / 8] >> (code % 8)) & 1u) != 0;
    };
    unsigned char evBits[(EV_MAX / 8) + 1] = {};
    if (::ioctl(fd, EVIOCGBIT(0, sizeof(evBits)), evBits) < 0) return false;
    if (!hasBit(evBits, sizeof(evBits), EV_KEY)) return false;

    unsigned char keyBits[(KEY_MAX / 8) + 1] = {};
    if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) < 0) return false;
    return hasBit(keyBits, sizeof(keyBits), KEY_A) ||
           hasBit(keyBits, sizeof(keyBits), KEY_LEFTCTRL) ||
           hasBit(keyBits, sizeof(keyBits), KEY_SPACE) ||
           hasBit(keyBits, sizeof(keyBits), KEY_ENTER);
}
} // namespace

void SystemStatusMonitor::startLinuxKeyboardMonitor()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    scanLinuxKeyboardDevices();
    if (m_kbdInotifyFd < 0) {
        m_kbdInotifyFd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (m_kbdInotifyFd >= 0) {
            // Never watch IN_OPEN on /dev/input (avoids self-trigger feedback loops);
            // IN_ATTRIB catches udev granting group `input` permissions after IN_CREATE.
            const int wd = ::inotify_add_watch(m_kbdInotifyFd, "/dev/input",
                                               IN_CREATE | IN_ATTRIB | IN_DELETE);
            if (wd < 0) {
                ::close(m_kbdInotifyFd);
                m_kbdInotifyFd = -1;
            } else {
                m_kbdInotifyNotifier = new QSocketNotifier(m_kbdInotifyFd, QSocketNotifier::Read, this);
                connect(m_kbdInotifyNotifier, &QSocketNotifier::activated, this, [this] {
                    alignas(struct inotify_event) char buf[4096];
                    bool shouldRescan = false;
                    while (true) {
                        const ssize_t n = ::read(m_kbdInotifyFd, buf, sizeof(buf));
                        if (n <= 0) break;
                        ssize_t off = 0;
                        while (off < n) {
                            const auto *ev = reinterpret_cast<const struct inotify_event *>(buf + off);
                            if (ev->len > 0 && std::strncmp(ev->name, "event", 5) == 0) {
                                shouldRescan = true;
                            }
                            off += static_cast<ssize_t>(sizeof(struct inotify_event) + ev->len);
                        }
                    }
                    if (shouldRescan && m_kbdRescanTimer) {
                        m_kbdRescanTimer->start(180);
                    }
                });
            }
        }
    }
}

void SystemStatusMonitor::stopLinuxKeyboardMonitor()
{
    if (m_kbdRescanTimer) m_kbdRescanTimer->stop();
    if (m_kbdInotifyNotifier) {
        m_kbdInotifyNotifier->setEnabled(false);
        delete m_kbdInotifyNotifier;
        m_kbdInotifyNotifier = nullptr;
    }
    if (m_kbdInotifyFd >= 0) {
        ::close(m_kbdInotifyFd);
        m_kbdInotifyFd = -1;
    }
    const QStringList paths = m_kbdDevices.keys();
    for (const QString &path : paths) {
        closeLinuxKeyboardDevice(path);
    }
}

void SystemStatusMonitor::closeLinuxKeyboardDevice(const QString &path)
{
    auto it = m_kbdDevices.find(path);
    if (it == m_kbdDevices.end()) return;
    LinuxKbdDevice dev = it.value();
    m_kbdDevices.erase(it);
    if (dev.notifier) {
        dev.notifier->setEnabled(false);
        delete dev.notifier;
    }
    if (dev.fd >= 0) {
        ::close(dev.fd);
    }
}

void SystemStatusMonitor::scanLinuxKeyboardDevices()
{
    QDir dir(QStringLiteral("/dev/input"));
    const QFileInfoList entries = dir.entryInfoList(
        {QStringLiteral("event*")},
        QDir::System | QDir::Files | QDir::Readable,
        QDir::Name);

    QSet<QString> present;
    for (const QFileInfo &fi : entries) {
        present.insert(fi.absoluteFilePath());
    }
    const QStringList existing = m_kbdDevices.keys();
    for (const QString &path : existing) {
        if (!present.contains(path)) {
            closeLinuxKeyboardDevice(path);
        }
    }

    for (const QFileInfo &fi : entries) {
        const QString path = fi.absoluteFilePath();
        if (m_kbdDevices.contains(path)) continue;
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (!isEvdevKeyboard(fd)) {
            ::close(fd);
            continue;
        }
        auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        m_kbdDevices.insert(path, LinuxKbdDevice{fd, notifier});
        connect(notifier, &QSocketNotifier::activated, this, [this, path, fd] {
            struct input_event ev{};
            bool gotKeyboardKey = false;
            bool deviceBroken = false;
            while (true) {
                const ssize_t n = ::read(fd, &ev, sizeof(ev));
                if (n == static_cast<ssize_t>(sizeof(ev))) {
                    if (ev.type == EV_KEY && (ev.value == 0 || ev.value == 1 || ev.value == 2) &&
                        isKeyboardKeyCode(ev.code)) {
                        gotKeyboardKey = true;
                    }
                } else if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
                    break;
                } else {
                    deviceBroken = true;
                    break;
                }
            }
            if (deviceBroken) {
                closeLinuxKeyboardDevice(path);
            }
            if (gotKeyboardKey) {
                notifyKeyboardActivity();
            }
        });
    }
}
#endif
