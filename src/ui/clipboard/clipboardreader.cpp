#include "clipboardreader.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QProcess>
#include <QTimer>
#include <QtEndian>
#include <memory>
#include <cstring>
#if defined(Q_OS_MACOS)
#include <libproc.h>
#include <sys/resource.h>
#endif

namespace {
constexpr qsizetype MaxTextUnits = 1024 * 1024;
constexpr qsizetype MaxPixels = 2 * 1024 * 1024;
constexpr qsizetype MaxFrame = 9 + 4 * MaxPixels;
QString helperProgram;

// All image frames have exactly width*height RGBA pixels, with no implicit
// decoder or caller-controlled allocation in the history-owning process.
bool fitsImage(quint32 width, quint32 height)
{
    return width && height && quint64(width) * height <= quint64(MaxPixels);
}
}

void ClipboardRead::registerHelper(const QString &executable)
{
    helperProgram = executable;
}

QByteArray ClipboardRead::encode(const Item &item)
{
    if (item.image.isNull()) {
        if (item.text.isEmpty() || item.text.size() > MaxTextUnits) return {};
        return 'T' + item.text.toUtf8();
    }
    if (!fitsImage(item.image.width(), item.image.height()) ||
        item.image.sizeInBytes() > 4 * MaxPixels) return {};
    const QImage pixels = item.image.convertToFormat(QImage::Format_RGBA8888);
    if (pixels.isNull()) return {};
    QByteArray frame(9, Qt::Uninitialized);
    frame[0] = 'I';
    qToBigEndian<quint32>(pixels.width(), frame.data() + 1);
    qToBigEndian<quint32>(pixels.height(), frame.data() + 5);
    for (int y = 0; y < pixels.height(); ++y)
        frame.append(reinterpret_cast<const char *>(pixels.constScanLine(y)), pixels.width() * 4);
    return frame;
}

ClipboardRead::Item ClipboardRead::decode(const QByteArray &frame)
{
    if (frame.isEmpty() || frame.size() > MaxFrame) return {};
    if (frame[0] == 'T') {
        if (frame.size() > 1 + 4 * MaxTextUnits) return {};
        QString text = QString::fromUtf8(frame.constData() + 1, frame.size() - 1);
        if (text.size() > MaxTextUnits || text.trimmed().isEmpty()) return {};
        return {std::move(text), {}};
    }
    if (frame[0] != 'I' || frame.size() < 9) return {};
    const quint32 width = qFromBigEndian<quint32>(frame.constData() + 1);
    const quint32 height = qFromBigEndian<quint32>(frame.constData() + 5);
    if (!fitsImage(width, height) || quint64(frame.size() - 9) != quint64(width) * height * 4) return {};
    QImage image(width, height, QImage::Format_RGBA8888);
    if (image.isNull()) return {};
    std::memcpy(image.bits(), frame.constData() + 9, size_t(frame.size() - 9));
    return {{}, std::move(image)};
}

ClipboardReader::ClipboardReader(QObject *parent) : QObject(parent) {}

void ClipboardReader::request(bool preferImage, std::function<void(ClipboardRead::Item)> receive)
{
    m_preferImage = preferImage;
    m_receive = std::move(receive);
    ++m_generation;
    if (m_process) {
        m_process->kill();
    } else {
        start();
    }
}

void ClipboardReader::cancel()
{
    ++m_generation;
    m_receive = {};
    if (m_process) m_process->kill();
}

void ClipboardReader::start()
{
    if (helperProgram.isEmpty() || !m_receive) return;
    auto *process = new QProcess(this);
    m_process = process;
    process->setStandardErrorFile(QProcess::nullDevice());
    process->setStandardInputFile(QProcess::nullDevice());
    const quint64 generation = m_generation;
    auto frame = std::make_shared<QByteArray>();
    auto collect = [frame, process] {
        if (frame->size() > MaxFrame) return;
        const qint64 available = qMin<qint64>(process->bytesAvailable(), MaxFrame + 1 - frame->size());
        if (available > 0) frame->append(process->read(available));
        if (frame->size() > MaxFrame) process->kill();
    };
    connect(process, &QProcess::readyReadStandardOutput, this, collect);
    auto complete = [this, process, generation, frame, collect](bool success) {
        if (m_process != process) return;
        collect();
        m_process = nullptr;
        process->deleteLater();
        if (generation != m_generation) {
            start();
            return;
        }
        auto receive = std::move(m_receive);
        if (success && receive) {
            auto item = ClipboardRead::decode(*frame);
            if (!item.text.isEmpty() || !item.image.isNull()) receive(std::move(item));
        }
    };
    connect(process, &QProcess::finished, this, [complete](int code, QProcess::ExitStatus status) {
        complete(status == QProcess::NormalExit && code == 0);
    });
    connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) complete(false);
    });
    QTimer::singleShot(4000, process, [process] { process->kill(); });
#ifdef Q_OS_MACOS
    // Cocoa may materialize promised pasteboard data. Monitor the isolated
    // helper's physical footprint because Darwin's RLIMIT_AS is a soft RSS hint.
    auto *watch = new QTimer(process);
    connect(watch, &QTimer::timeout, process, [process] {
        rusage_info_v2 usage{};
        if (process->processId() && proc_pid_rusage(pid_t(process->processId()), RUSAGE_INFO_V2,
                reinterpret_cast<rusage_info_t *>(&usage)) == 0 &&
            usage.ri_phys_footprint > 192 * 1024 * 1024ULL)
            process->kill();
    });
    watch->start(40);
#endif
    const bool wayland = QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
    process->start(helperProgram, {QStringLiteral("--read-clipboard"),
                    wayland ? QStringLiteral("wayland") : QStringLiteral("qt"),
                    m_preferImage ? QStringLiteral("image") : QStringLiteral("text")});
}
