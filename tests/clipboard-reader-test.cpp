#include "clipboardreader.h"

#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QThread>
#include <cstdlib>
#include <cstdio>

namespace {
int failures = 0;

void check(bool condition, const char *name)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL %s\n", name);
    ++failures;
}

int fixture(const char *type)
{
    const QByteArray mode = qgetenv("FB_CLIP_TEST");
    if (mode == "slow") QThread::msleep(350);
    QByteArray frame;
    if (mode == "malformed") frame = QByteArrayLiteral("Iwrong");
    else if (qstrcmp(type, "text") == 0) frame = QByteArrayLiteral("Tfixture text");
    else {
        QImage image(3, 2, QImage::Format_ARGB32);
        image.fill(Qt::red);
        frame = ClipboardRead::encode({{}, image});
    }
    std::fwrite(frame.constData(), 1, size_t(frame.size()), stdout);
    return 0;
}

bool waitUntil(const std::function<bool()> &done, int msec)
{
    QDeadlineTimer timer(msec);
    while (!done() && !timer.hasExpired()) {
        QCoreApplication::processEvents();
        QThread::msleep(3);
    }
    return done();
}
}

int main(int argc, char **argv)
{
    if (argc == 4 && qstrcmp(argv[1], "--parent-probe") == 0)
        return ClipboardRead::runHelper(argc, argv);
    if (argc == 4 && qstrcmp(argv[1], "--read-clipboard") == 0) return fixture(argv[3]);
    QGuiApplication app(argc, argv);
    ClipboardRead::registerHelper(app.applicationFilePath());

#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    // Unsupported backend avoids creating a GUI or accessing any clipboard.
    const auto program = app.applicationFilePath();
    const QStringList probe{"--parent-probe", "invalid-backend", "text"};
    check(QProcess::execute(program, probe) == 1, "direct child reaches backend validation");
    check(QProcess::execute(QStringLiteral("/bin/sh"),
          {QStringLiteral("-c"), QStringLiteral("\"$@\"; status=$?; exit \"$status\""),
           QStringLiteral("probe"), program, probe[0], probe[1], probe[2]}) == 3,
          "unrelated parent rejected before clipboard initialization");
#endif
    const QString text = QStringLiteral("fixture · 文字");
    check(ClipboardRead::decode(ClipboardRead::encode({text, {}})).text == text, "UTF-8 preserves text");
    check(ClipboardRead::encode({QString(1024 * 1024 + 1, QLatin1Char('a')), {}}).isEmpty(), "text cap");
    auto invalidImage = [](const QByteArray &frame) { return ClipboardRead::decode(frame).image.isNull(); };
    check(invalidImage(QByteArray("I\0\0\0\2\0\0\0\2abc", 12)), "truncated pixels");
    check(invalidImage(QByteArray(9, char(255)).replace(0, 1, "I")), "overflowing dimensions");
    check(invalidImage(QByteArray(9, '\0').replace(0, 1, "I")), "zero dimensions");
    {
        ClipboardReader reader(&app);
        int stale = 0, current = 0;
        qputenv("FB_CLIP_TEST", "slow");
        reader.request(false, [&](ClipboardRead::Item) { ++stale; });
        qputenv("FB_CLIP_TEST", "fast");
        reader.request(true, [&](ClipboardRead::Item item) {
            if (item.image.size() == QSize(3, 2) && item.image.pixelColor(1, 0) == Qt::red) ++current;
        });
        check(waitUntil([&] { return current == 1; }, 3000), "latest generation delivers exact image");
        check(stale == 0, "superseded read discarded");
        qputenv("FB_CLIP_TEST", "slow");
        reader.request(false, [&](ClipboardRead::Item) { ++stale; });
        reader.cancel();
        waitUntil([&] { return stale != 0; }, 450);
        check(stale == 0, "disabled recording discards pending callback");
        qputenv("FB_CLIP_TEST", "malformed");
        reader.request(false, [&](ClipboardRead::Item) { ++stale; });
        waitUntil([&] { return stale != 0; }, 450);
        check(stale == 0, "damaged frames never enter history");
        qputenv("FB_CLIP_TEST", "fast");
        reader.request(false, [&](ClipboardRead::Item item) {
            if (item.text == QLatin1String("fixture text")) ++current;
        });
        check(waitUntil([&] { return current == 2; }, 3000), "next clipboard can be read after rejection");
    }
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
