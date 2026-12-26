#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QString>
#include <functional>

class QProcess;

namespace ClipboardRead {
struct Item {
    QString text;
    QImage image;
};

// Only the production entrypoint registers a helper executable.
void registerHelper(const QString &executable);
int runHelper(int &argc, char **argv);
QByteArray encode(const Item &item);
Item decode(const QByteArray &frame);
// Internal helper protocol output; writes an existing frame verbatim to stdout.
bool writeFrame(const QByteArray &frame);
}

class ClipboardReader final : public QObject {
public:
    explicit ClipboardReader(QObject *parent);
    void request(bool preferImage, std::function<void(ClipboardRead::Item)> receive);
    void cancel();

private:
    void start();
    QProcess *m_process = nullptr;
    std::function<void(ClipboardRead::Item)> m_receive;
    bool m_preferImage = false;
    quint64 m_generation = 0;
};
