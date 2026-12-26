#pragma once

#include "release_update.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class ReleaseUpdateChecker : public QObject
{
    Q_OBJECT
public:
    explicit ReleaseUpdateChecker(QObject *parent = nullptr);
    static ReleaseUpdateChecker *instance();

    enum class Status { Idle, Checking, Current, Available, Error };
    Q_ENUM(Status)
    Status status() const { return m_status; }
    QString currentVersion() const;
    const std::optional<ReleaseUpdate::Release> &latest() const { return m_latest; }
    bool available() const;
    bool ignored() const;
    bool critical() const;
    bool autoCheckUpdates() const;
    void setAutoCheckUpdates(bool enabled);
    void startBackgroundChecks();
    void maybeAutoCheck();
    void checkNow();
    void ignore();
    void restore();
    void openReleasePage();

signals:
    void changed();

private:
    static bool automatedChecksDisabled();
    void consumeReply(QNetworkReply *reply);
    void finishReply(QNetworkReply *reply);
    void loadCache();

    QNetworkAccessManager *m_network;
    QTimer *m_startup;
    QTimer *m_periodic;
    QTimer *m_deadline;
    QPointer<QNetworkReply> m_reply;
    QUrl m_endpoint;
    QUrl m_etagEndpoint;
    std::optional<ReleaseUpdate::Release> m_latest;
    QByteArray m_etag;
    QByteArray m_sentEtag;
    QByteArray m_payload;
    bool m_rejected = false;
    bool m_backgroundStarted = false;
    Status m_status = Status::Idle;
};
