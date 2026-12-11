#include "clipboardreader.h"

#include <QBuffer>
#include <QClipboard>
#include <QDeadlineTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QProcess>
#include <QStandardPaths>
#include <cstdio>
#include <cstring>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif
#ifdef Q_OS_UNIX
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_MACOS
#include <libproc.h>
#endif
#ifdef Q_OS_LINUX
#include <signal.h>
#include <sys/prctl.h>
#endif

namespace {
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
bool launchedBySameExecutable()
{
    // This process reads the clipboard with the application's platform identity.
    // Limit that service to a direct child of the application itself.
    const pid_t parent = ::getppid();
    if (parent <= 1) return false;
    struct stat selfStat{}, parentStat{};
#ifdef Q_OS_MACOS
    char selfPath[PROC_PIDPATHINFO_MAXSIZE], parentPath[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(::getpid(), selfPath, sizeof(selfPath)) <= 0 ||
        proc_pidpath(parent, parentPath, sizeof(parentPath)) <= 0) return false;
#else
    constexpr char selfPath[] = "/proc/self/exe";
    const QByteArray parentExe = "/proc/" + QByteArray::number(parent) + "/exe";
    const char *parentPath = parentExe.constData();
#endif
    return ::stat(selfPath, &selfStat) == 0 && ::stat(parentPath, &parentStat) == 0 &&
           selfStat.st_dev == parentStat.st_dev && selfStat.st_ino == parentStat.st_ino &&
           ::getppid() == parent;
}
#endif

ClipboardRead::Item decodeImage(QByteArray data)
{
    if (data.isEmpty() || data.size() > 16 * 1024 * 1024) return {};
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QSize size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 2 * 1024 * 1024) return {};
    return {{}, reader.read()};
}

#ifdef Q_OS_LINUX
bool constrainMemory()
{
    // Qt and the graphics driver may already have reserved address space.
    // Bound the additional mappings allowed during data retrieval and decoding.
    QFile stat(QStringLiteral("/proc/self/statm"));
    if (!stat.open(QIODevice::ReadOnly)) return false;
    bool ok = false;
    quint64 pages = stat.read(256).split(' ').first().toULongLong(&ok);
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    struct rlimit limit;
    if (!ok || pageSize <= 0 || ::getrlimit(RLIMIT_AS, &limit) != 0) return false;
    const rlim_t bytes = pages * quint64(pageSize) + 160 * 1024 * 1024ULL;
    limit.rlim_cur = qMin(limit.rlim_cur, bytes);
    return ::setrlimit(RLIMIT_AS, &limit) == 0;
}

ClipboardRead::Item waylandItem(bool image)
{
    // wl-paste uses the compositor's data-control protocol on KDE. A newly
    // launched, unfocused Qt window cannot request the main app's selection.
    const QString program = QStandardPaths::findExecutable(QStringLiteral("wl-paste"));
    if (program.isEmpty()) return {};
    QProcess proc;
    const pid_t parent = ::getpid();
    proc.setChildProcessModifier([parent] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parent) ::_exit(1);
    });
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.start(program, {QStringLiteral("--no-newline"), QStringLiteral("--type"),
                         image ? QStringLiteral("image") : QStringLiteral("text")});
    if (!proc.waitForStarted(600)) return {};
    const qsizetype cap = image ? 16 * 1024 * 1024 : 4 * 1024 * 1024;
    QByteArray data;
    QDeadlineTimer deadline(2200);
    while (true) {
        const qint64 available = qMin<qint64>(proc.bytesAvailable(), cap + 1 - data.size());
        if (available > 0) data.append(proc.read(available));
        if (data.size() > cap || deadline.hasExpired()) {
            proc.kill();
            proc.waitForFinished();
            return {};
        }
        if (proc.state() == QProcess::NotRunning) break;
        proc.waitForReadyRead(int(deadline.remainingTime()));
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) return {};
    if (!image) return {QString::fromUtf8(data), {}};

    return decodeImage(std::move(data));
}
#endif

int sendItem(const ClipboardRead::Item &item)
{
    return ClipboardRead::writeFrame(ClipboardRead::encode(item)) ? 0 : 1;
}
} // namespace

bool ClipboardRead::writeFrame(const QByteArray &frame)
{
    if (frame.isEmpty()) return false;
#ifdef Q_OS_WIN
    // CRT text mode expands LF even when stdout is a QProcess pipe.
    if (::_setmode(::_fileno(stdout), _O_BINARY) == -1) return false;
#endif
    return std::fwrite(frame.constData(), 1, size_t(frame.size()), stdout) == size_t(frame.size()) &&
           std::fflush(stdout) == 0 && std::ferror(stdout) == 0;
}

int ClipboardRead::runHelper(int &argc, char **argv)
{
    if (argc != 4 || (std::strcmp(argv[3], "image") && std::strcmp(argv[3], "text"))) return 1;
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    if (!launchedBySameExecutable()) return 3;
#endif
    const bool image = !std::strcmp(argv[3], "image");
#ifdef Q_OS_UNIX
    ::alarm(5); // also bounds orphaned helpers if their observing app exits abruptly
    struct rlimit core = {0, 0};
    if (::setrlimit(RLIMIT_CORE, &core) != 0) return 1;
#endif
    QImageReader::setAllocationLimit(8);
#ifdef Q_OS_LINUX
    if (!std::strcmp(argv[2], "wayland")) {
        QCoreApplication app(argc, argv);
        return constrainMemory() ? sendItem(waylandItem(image)) : 1;
    }
#endif
    if (std::strcmp(argv[2], "qt")) return 1;
    QGuiApplication app(argc, argv);
#ifdef Q_OS_LINUX
    if (!constrainMemory()) return 1;
#endif
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime) return 1;
    if (image) {
        if (mime->hasImage())
            return sendItem({{}, qvariant_cast<QImage>(mime->imageData())});
        for (const auto &format : mime->formats()) {
            if (format.startsWith(QLatin1String("image/")))
                return sendItem(decodeImage(mime->data(format)));
        }
    }
    if (!image && mime->hasText())
        return sendItem({mime->text(), {}});
    return 1;
}
