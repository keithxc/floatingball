#pragma once

#include <QByteArray>
#include <QLocalServer>
#include <QLockFile>
#include <functional>
#include <memory>

class SingleInstance
{
public:
    enum class Result { Primary, Forwarded, Failed };

    static QString defaultEndpoint();
    Result start(const QString &endpoint, const QByteArray &command);
    void receive(QObject *context, std::function<void(const QByteArray &)> dispatch);

private:
    // Closing the listener must precede releasing the election lock.
    std::unique_ptr<QLockFile> m_lock;
    int m_clients = 0;
    QLocalServer m_server;
};
