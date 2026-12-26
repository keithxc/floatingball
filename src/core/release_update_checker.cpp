#include "release_update_checker.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QNetworkProxy>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <algorithm>

namespace {
constexpr qsizetype payloadLimit = 1024 * 1024;
constexpr int timeoutMs = 12000;
constexpr int startupMs = 3500;
constexpr int periodicMs = 12 * 60 * 60 * 1000;
constexpr qint64 throttleSecs = 6 * 60 * 60;

QSettings settings()
{
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope,
                     QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
}

std::string_view view(const QByteArray &bytes)
{
    return {bytes.constData(), static_cast<size_t>(bytes.size())};
}

// One entity-tag, bounded ASCII, without header delimiters or control bytes.
bool validEtag(const QByteArray &tag)
{
    if (tag.size() < 2 || tag.size() > 1024) return false;
    const qsizetype first = tag.startsWith("W/") ? 2 : 0;
    if (tag.size() < first + 2 || tag[first] != '"' || tag.back() != '"') return false;
    for (qsizetype i = first + 1; i < tag.size() - 1; ++i) {
        const auto c = static_cast<unsigned char>(tag[i]);
        if (c < 0x21 || c > 0x7e || c == '"') return false;
    }
    return true;
}

QUrl endpoint()
{
    if (!qEnvironmentVariableIsSet("FLOATINGBALL_UPDATE_API_URL"))
        return QUrl(QString::fromLatin1(ReleaseUpdate::apiUrl));
    QUrl custom(qEnvironmentVariable("FLOATINGBALL_UPDATE_API_URL"), QUrl::StrictMode);
    // Pin localhost to a numeric loopback instead of trusting DNS/hosts mappings.
    if (custom.host().compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0)
        custom.setHost(QStringLiteral("127.0.0.1"));
    // Test endpoints cannot turn an environment override into an arbitrary host.
    const QHostAddress host(custom.host());
    if (custom.isValid() && host.isLoopback() && custom.userInfo().isEmpty() &&
        !custom.hasFragment() && (custom.scheme() == QLatin1String("http") ||
                                 custom.scheme() == QLatin1String("https"))) return custom;
    // An explicitly configured but invalid endpoint must fail closed.
    return {};
}

QStringList ignoredTags(const QSettings &s)
{
    auto tags = s.value(QStringLiteral("updates/ignoredTags")).toStringList();
    const auto legacy = s.value(QStringLiteral("updates/ignoredTag")).toString();
    if (!legacy.isEmpty() && !tags.contains(legacy)) tags.append(legacy);
    return tags;
}
}

ReleaseUpdateChecker::ReleaseUpdateChecker(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this)),
      m_startup(new QTimer(this)), m_periodic(new QTimer(this)),
      m_deadline(new QTimer(this)), m_endpoint(endpoint())
{
    m_network->setStrictTransportSecurityEnabled(true);
    m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    if (QHostAddress(m_endpoint.host()).isLoopback()) m_network->setProxy(QNetworkProxy::NoProxy);
    m_startup->setSingleShot(true);
    m_startup->setInterval(startupMs);
    m_periodic->setInterval(periodicMs);
    m_deadline->setSingleShot(true);
    m_deadline->setInterval(timeoutMs);
    m_deadline->setTimerType(Qt::PreciseTimer);
    connect(m_startup, &QTimer::timeout, this, &ReleaseUpdateChecker::maybeAutoCheck);
    connect(m_periodic, &QTimer::timeout, this, &ReleaseUpdateChecker::maybeAutoCheck);
    connect(m_deadline, &QTimer::timeout, this, [this] {
        if (m_reply) {
            m_rejected = true;
            m_reply->abort();
        }
    });
    loadCache();
}

ReleaseUpdateChecker *ReleaseUpdateChecker::instance()
{
    auto *application = QCoreApplication::instance();
    if (!application) return nullptr;
    // Application ownership also makes a fresh instance possible after teardown.
    for (auto *child : application->children())
        if (auto *checker = qobject_cast<ReleaseUpdateChecker *>(child)) return checker;
    return new ReleaseUpdateChecker(application);
}

QString ReleaseUpdateChecker::currentVersion() const
{
#ifdef FLOATINGBALL_VERSION
    return QStringLiteral(FLOATINGBALL_VERSION);
#else
    return QCoreApplication::applicationVersion();
#endif
}

bool ReleaseUpdateChecker::available() const
{
    return m_latest && ReleaseUpdate::newer(m_latest->tag, currentVersion().toStdString());
}

bool ReleaseUpdateChecker::critical() const
{
    return available() && m_latest->urgency == ReleaseUpdate::Urgency::Critical;
}

bool ReleaseUpdateChecker::ignored() const
{
    return available() && !critical() && ignoredTags(settings()).contains(QString::fromStdString(m_latest->tag));
}

bool ReleaseUpdateChecker::autoCheckUpdates() const
{
    // Read each time: profile import/restore can replace settings at runtime.
    return settings().value(QStringLiteral("updates/autoCheckUpdates"), true).toBool();
}

void ReleaseUpdateChecker::setAutoCheckUpdates(bool enabled)
{
    const bool previous = autoCheckUpdates();
    // Profile writes may have already stored this value. Still reconcile timers.
    if (previous != enabled) {
        auto s = settings();
        s.setValue(QStringLiteral("updates/autoCheckUpdates"), enabled);
        s.sync();
    }
    if (!enabled) {
        m_startup->stop();
        m_periodic->stop();
    } else if (m_backgroundStarted) {
        startBackgroundChecks();
    }
    if (previous != enabled) emit changed();
}

bool ReleaseUpdateChecker::automatedChecksDisabled()
{
    if (QStandardPaths::isTestModeEnabled() ||
        qEnvironmentVariable("FLOATINGBALL_DISABLE_UPDATE_CHECK") == QLatin1String("1")) return true;
    auto disabledPlatform = [](QString platform) {
        platform = platform.section(QLatin1Char(':'), 0, 0).trimmed().toLower();
        return platform == QLatin1String("offscreen") || platform == QLatin1String("minimal") ||
               platform == QLatin1String("test");
    };
    const auto *gui = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    return disabledPlatform(qEnvironmentVariable("QT_QPA_PLATFORM")) ||
           (gui && disabledPlatform(QGuiApplication::platformName()));
}

void ReleaseUpdateChecker::startBackgroundChecks()
{
    m_backgroundStarted = true;
    if (!autoCheckUpdates() || automatedChecksDisabled()) {
        m_startup->stop();
        m_periodic->stop();
        return;
    }
    // Repeated startup calls must not postpone the initial check or duplicate it.
    if (!m_periodic->isActive()) {
        m_startup->start();
        m_periodic->start();
    }
}

void ReleaseUpdateChecker::maybeAutoCheck()
{
    if (!autoCheckUpdates() || automatedChecksDisabled()) return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 previous = settings().value(QStringLiteral("updates/lastCheckUnix"), 0).toLongLong();
    // Future timestamps (clock rollback/profile restore) do not suppress checks forever.
    if (previous > 0 && previous <= now && now - previous < throttleSecs) return;
    checkNow();
}

void ReleaseUpdateChecker::checkNow()
{
    if (m_reply) return;
    m_endpoint = endpoint();
    if (m_endpoint.isEmpty()) {
        m_status = Status::Error;
        emit changed();
        return;
    }
    m_network->setProxy(QHostAddress(m_endpoint.host()).isLoopback()
                            ? QNetworkProxy::NoProxy : QNetworkProxy::DefaultProxy);
    auto s = settings();
    s.setValue(QStringLiteral("updates/lastCheckUnix"), QDateTime::currentSecsSinceEpoch());
    s.sync();
    m_payload.clear();
    m_rejected = false;
    m_sentEtag = m_latest && m_etagEndpoint == m_endpoint && validEtag(m_etag) ? m_etag : QByteArray();
    QNetworkRequest request(m_endpoint);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(timeoutMs);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    request.setRawHeader("User-Agent", "FloatingBall/" + currentVersion().toUtf8() + " (Desktop)");
    if (!m_sentEtag.isEmpty()) request.setRawHeader("If-None-Match", m_sentEtag);
    auto *reply = m_network->get(request);
    m_reply = reply;
    reply->setReadBufferSize(64 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] { consumeReply(reply); });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { finishReply(reply); });
    m_deadline->start();
    m_status = Status::Checking;
    emit changed();
}

void ReleaseUpdateChecker::consumeReply(QNetworkReply *reply)
{
    if (m_rejected || m_reply != reply) return;
    while (reply->bytesAvailable() > 0) {
        // Qt exposes decompressed bytes here. Never readAll() an unbounded reply.
        const auto count = std::min<qsizetype>(64 * 1024, payloadLimit - m_payload.size() + 1);
        const QByteArray chunk = reply->read(count);
        if (chunk.isEmpty()) break;
        if (chunk.size() > payloadLimit - m_payload.size()) {
            m_rejected = true;
            reply->abort();
            return;
        }
        m_payload.append(chunk);
    }
}

void ReleaseUpdateChecker::finishReply(QNetworkReply *reply)
{
    if (m_reply != reply) return;
    consumeReply(reply);
    // An abort during the final drain can finish the reply reentrantly.
    if (m_reply != reply) return;
    m_deadline->stop();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool transportOk = !m_rejected && reply->error() == QNetworkReply::NoError;
    const QByteArray nextEtag = reply->rawHeader("ETag");
    m_reply.clear();
    reply->deleteLater();
    bool success = transportOk && code == 304 && m_latest && !m_sentEtag.isEmpty();
    if (transportOk && code == 200) {
        if (auto parsed = ReleaseUpdate::parseGithub(view(m_payload))) {
            m_latest = std::move(parsed);
            m_etag = validEtag(nextEtag) ? nextEtag : QByteArray();
            m_etagEndpoint = m_endpoint;
            const auto json = ReleaseUpdate::serialize(*m_latest);
            auto s = settings();
            s.setValue(QStringLiteral("updates/cache"), QByteArray(json.data(), static_cast<qsizetype>(json.size())));
            if (m_etag.isEmpty()) {
                s.remove(QStringLiteral("updates/etag"));
                s.remove(QStringLiteral("updates/etagEndpoint"));
            } else {
                s.setValue(QStringLiteral("updates/etag"), m_etag);
                s.setValue(QStringLiteral("updates/etagEndpoint"), m_etagEndpoint.toString(QUrl::FullyEncoded));
            }
            s.sync();
            success = true;
        }
    }
    m_payload.clear();
    m_status = success ? (available() ? Status::Available : Status::Current) : Status::Error;
    emit changed();
}

void ReleaseUpdateChecker::loadCache()
{
    auto s = settings();
    const QByteArray cache = s.value(QStringLiteral("updates/cache")).toByteArray();
    if (cache.size() <= payloadLimit) m_latest = ReleaseUpdate::deserialize(view(cache));
    if (!cache.isEmpty() && !m_latest) {
        for (const auto *key : {"cache", "etag", "etagEndpoint", "lastCheckUnix"})
            s.remove(QStringLiteral("updates/") + QLatin1String(key));
        s.sync();
    }
    const QByteArray tag = s.value(QStringLiteral("updates/etag")).toByteArray();
    if (m_latest && validEtag(tag)) {
        m_etag = tag;
        m_etagEndpoint = QUrl(s.value(QStringLiteral("updates/etagEndpoint")).toString(), QUrl::StrictMode);
    }
    if (m_latest) m_status = available() ? Status::Available : Status::Current;
}

void ReleaseUpdateChecker::ignore()
{
    if (!available() || critical() || ignored()) return;
    auto s = settings();
    const auto tag = QString::fromStdString(m_latest->tag);
    auto tags = ignoredTags(s);
    tags.append(tag);
    s.setValue(QStringLiteral("updates/ignoredTags"), tags);
    s.setValue(QStringLiteral("updates/ignoredTag"), tag);
    s.sync();
    emit changed();
}

void ReleaseUpdateChecker::restore()
{
    if (!m_latest) return;
    auto s = settings();
    const auto tag = QString::fromStdString(m_latest->tag);
    auto tags = ignoredTags(s);
    if (!tags.removeAll(tag)) return;
    if (tags.isEmpty()) s.remove(QStringLiteral("updates/ignoredTags"));
    else s.setValue(QStringLiteral("updates/ignoredTags"), tags);
    if (s.value(QStringLiteral("updates/ignoredTag")).toString() == tag)
        s.remove(QStringLiteral("updates/ignoredTag"));
    s.sync();
    emit changed();
}

void ReleaseUpdateChecker::openReleasePage()
{
    const std::string safe = m_latest ? ReleaseUpdate::safeUrl(m_latest->url, m_latest->tag)
                                        : std::string(ReleaseUpdate::webUrl);
    QDesktopServices::openUrl(QUrl(QString::fromStdString(safe)));
}
