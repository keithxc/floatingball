#include "release_update_checker.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <cstdlib>
#include <functional>
#include <memory>
#include <vector>

namespace {
using Status = ReleaseUpdateChecker::Status;
constexpr int cap = 1024 * 1024;
int checks = 0;

class TestMode
{
    const bool previous = QStandardPaths::isTestModeEnabled();
public:
    explicit TestMode(bool enabled) { QStandardPaths::setTestModeEnabled(enabled); }
    ~TestMode() { QStandardPaths::setTestModeEnabled(previous); }
};

void check(bool result, const char *message)
{
    ++checks;
    if (!result) {
        QTextStream(stderr) << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

bool waitFor(const std::function<bool()> &condition, int timeout = 2000)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (condition()) return true;
        QThread::msleep(1);
    } while (timer.elapsed() < timeout);
    return condition();
}

void pump(int milliseconds = 30)
{
    waitFor([] { return false; }, milliseconds);
}

QSettings settings()
{
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
}

void clearSettings()
{
    auto s = settings();
    s.clear();
    s.sync();
}

QByteArray releaseJson(const QString &tag = QStringLiteral("v999.0.0"))
{
    return QJsonDocument(QJsonObject{{"tag_name", tag}, {"draft", false}, {"prerelease", false},
        {"html_url", QStringLiteral("https://github.com/keithxc/floatingball/releases/tag/") + tag},
        {"published_at", "2026-12-12T00:00:00Z"}, {"name", "FloatingBall"},
        {"body", "Maintenance release."}}).toJson(QJsonDocument::Compact);
}

void seed(const ReleaseUpdate::Release &release, const QByteArray &etag = {})
{
    auto s = settings();
    const auto data = ReleaseUpdate::serialize(release);
    s.setValue("updates/cache", QByteArray(data.data(), static_cast<qsizetype>(data.size())));
    s.setValue("updates/etag", etag);
    s.setValue("updates/etagEndpoint", qEnvironmentVariable("FLOATINGBALL_UPDATE_API_URL"));
    s.sync();
}

ReleaseUpdate::Release cachedRelease(ReleaseUpdate::Urgency urgency = ReleaseUpdate::Urgency::Optional)
{
    ReleaseUpdate::Release release;
    release.tag = "v999.0.0";
    release.url = "https://github.com/keithxc/floatingball/releases/tag/v999.0.0";
    release.publishedAt = "2026-12-12T00:00:00Z";
    release.notice = "Update advisory";
    release.summary = "Maintenance release.";
    release.localized["de"] = "Aktualisierung";
    release.urgency = urgency;
    return release;
}

class Server : public QObject
{
public:
    QTcpServer tcp;
    std::vector<QByteArray> requests;
    std::function<void(QTcpSocket *, const QByteArray &)> serve;
    int disconnected = 0;

    Server()
    {
        const bool listening = tcp.listen(QHostAddress::LocalHost, 0);
        if (!listening) QTextStream(stderr) << "Loopback listen: " << tcp.errorString() << '\n';
        check(listening, "bind isolated loopback server");
        qputenv("FLOATINGBALL_UPDATE_API_URL", QByteArray("http://127.0.0.1:") +
                QByteArray::number(tcp.serverPort()) + "/latest");
        connect(&tcp, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = tcp.nextPendingConnection()) {
                socket->setParent(this);
                auto input = std::make_shared<QByteArray>();
                auto handled = std::make_shared<bool>(false);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, input, handled] {
                    input->append(socket->readAll());
                    if (*handled || !input->contains("\r\n\r\n")) return;
                    *handled = true;
                    requests.push_back(*input);
                    if (serve) serve(socket, *input);
                });
                connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    ++disconnected;
                    socket->deleteLater();
                });
            }
        });
    }

    static void respond(QTcpSocket *socket, int status, const QByteArray &body = {},
                        const QByteArray &headers = {})
    {
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " Response\r\nConnection: close\r\n"
                      "Content-Length: " + QByteArray::number(body.size()) + "\r\n" + headers + "\r\n" + body);
        socket->disconnectFromHost();
    }

    void json(const QByteArray &body = releaseJson(), const QByteArray &etag = "\"release-one\"")
    {
        serve = [body, etag](QTcpSocket *socket, const QByteArray &) {
            respond(socket, 200, body, "Content-Type: application/json\r\nETag: " + etag + "\r\n");
        };
    }
};

void finish(ReleaseUpdateChecker &checker, Status expected, int timeout = 2000)
{
    check(waitFor([&] { return checker.status() != Status::Checking; }, timeout), "async check finishes");
    check(checker.status() == expected, "expected completion status");
}

void run(ReleaseUpdateChecker &checker, Status expected, int timeout = 2000)
{
    checker.checkNow();
    check(checker.status() == Status::Checking, "manual check enters Checking");
    finish(checker, expected, timeout);
}

QTimer *timerWithInterval(ReleaseUpdateChecker &checker, int interval)
{
    for (auto *timer : checker.findChildren<QTimer *>())
        if (timer->interval() == interval) return timer;
    check(false, "expected production timer exists");
    return nullptr;
}

class UrlCapture : public QObject
{
    Q_OBJECT
public:
    QUrl url;
public slots:
    void capture(const QUrl &value) { url = value; }
};

void offlineState()
{
    clearSettings();
    {
        ReleaseUpdateChecker checker;
        check(checker.status() == Status::Idle && !checker.latest(), "empty settings start Idle");
        check(checker.autoCheckUpdates(), "automatic checks default true");
        checker.setAutoCheckUpdates(false);
        check(!checker.autoCheckUpdates(), "automatic preference stored false");
        settings().setValue("updates/autoCheckUpdates", true);
        check(checker.autoCheckUpdates(), "automatic preference follows external profile restore");
        check(!checker.available() && !checker.ignored() && !checker.critical(), "no cached update has no advisory state");
        UrlCapture capture;
        QDesktopServices::setUrlHandler("https", &capture, "capture");
        checker.openReleasePage();
        QDesktopServices::unsetUrlHandler("https");
        check(capture.url.toString() == QString::fromLatin1(ReleaseUpdate::webUrl), "empty cache opens official latest page");
    }
    for (const auto urgency : {ReleaseUpdate::Urgency::Optional, ReleaseUpdate::Urgency::Recommended,
                               ReleaseUpdate::Urgency::Critical}) {
        auto release = cachedRelease(urgency);
        seed(release, "\"persisted\"");
        settings().remove("updates/ignoredTag");
        {
            ReleaseUpdateChecker checker;
            check(checker.available() && checker.status() == Status::Available, "valid cache restores offline availability");
            check(checker.latest()->localized.at("de") == "Aktualisierung", "cached localized metadata retained");
            checker.ignore();
            check(checker.ignored() == (urgency != ReleaseUpdate::Urgency::Critical), "only noncritical updates can be ignored");
        }
        ReleaseUpdateChecker restored;
        check(restored.ignored() == (urgency != ReleaseUpdate::Urgency::Critical), "ignore behavior survives recreation");
        restored.restore();
        check(!restored.ignored() && !settings().contains("updates/ignoredTag"), "restore clears suppression on disk");
    }
    clearSettings();
    qputenv("FLOATINGBALL_DISABLE_UPDATE_CHECK", "1");
    ReleaseUpdateChecker checker;
    checker.startBackgroundChecks();
    checker.maybeAutoCheck();
    for (auto *timer : checker.findChildren<QTimer *>())
        check(!timer->isActive(), "disabled automation starts no timer");
    auto *network = checker.findChild<QNetworkAccessManager *>();
    check(network && network->isStrictTransportSecurityEnabled(), "offline construction enables HSTS");
    check(network->findChildren<QNetworkReply *>().isEmpty(), "disabled automation creates no reply");
    qunsetenv("FLOATINGBALL_DISABLE_UPDATE_CHECK");
    pump(5);
    check(checker.status() == Status::Idle, "offline construction remains side-effect free");
}

void offlinePolicies()
{
    clearSettings();
    ReleaseUpdateChecker checker;
    const auto blocked = [&] {
        checker.startBackgroundChecks();
        checker.maybeAutoCheck();
        for (auto *timer : checker.findChildren<QTimer *>())
            check(!timer->isActive(), "automation guard prevents all timers");
        check(checker.status() == Status::Idle &&
              checker.findChild<QNetworkAccessManager *>()->findChildren<QNetworkReply *>().isEmpty(),
              "automation guard creates no request");
    };
    blocked();
    {
        TestMode normal(false);
        settings().setValue("updates/autoCheckUpdates", QStringLiteral("true"));
        settings().sync();
        checker.setAutoCheckUpdates(true);
        auto *startup = timerWithInterval(checker, 3500);
        auto *periodic = timerWithInterval(checker, 12 * 3600 * 1000);
        check(startup->isActive() && periodic->isActive(), "scheduling resumes after test-disabled initial startup");
        check(settings().value("updates/autoCheckUpdates").metaType().id() == QMetaType::QString,
              "reconciling timers preserves profile-written preference representation");
        const auto remaining = startup->remainingTime();
        pump(20);
        checker.startBackgroundChecks();
        check(startup->remainingTime() <= remaining, "repeated start does not postpone startup delay");
        checker.setAutoCheckUpdates(false);
        check(!startup->isActive() && !periodic->isActive(), "disabled preference cancels both timers");
        blocked();
        settings().setValue("updates/autoCheckUpdates", true);
        for (const auto *platform : {"offscreen", "minimal", "test", "offscreen:fontengine=freetype"}) {
            qputenv("QT_QPA_PLATFORM", platform);
            blocked();
        }
        qunsetenv("QT_QPA_PLATFORM");
        qputenv("FLOATINGBALL_DISABLE_UPDATE_CHECK", "1");
        blocked();
        qunsetenv("FLOATINGBALL_DISABLE_UPDATE_CHECK");
    }
    for (const auto &bad : {QByteArray("invalid"), QByteArray(cap + 1, 'x')}) {
        clearSettings();
        settings().setValue("updates/cache", bad);
        settings().setValue("updates/etag", QByteArray("\"stale\""));
        settings().setValue("updates/etagEndpoint", "http://127.0.0.1:1/latest");
        settings().setValue("updates/lastCheckUnix", QDateTime::currentSecsSinceEpoch());
        ReleaseUpdateChecker corrupt;
        check(corrupt.status() == Status::Idle && !corrupt.latest(), "corrupt cache starts idle without stale data");
        for (const auto *key : {"cache", "etag", "etagEndpoint", "lastCheckUnix"})
            check(!settings().contains(QStringLiteral("updates/") + QLatin1String(key)), "corrupt cache removes all recovery blockers");
    }
    clearSettings();
    settings().setValue("updates/cache", QByteArray());
    settings().setValue("updates/lastCheckUnix", 123);
    ReleaseUpdateChecker empty;
    check(settings().value("updates/lastCheckUnix").toLongLong() == 123, "empty cache does not erase legitimate throttle");
}

void invalidEndpointOverrides()
{
    const auto previous = qgetenv("FLOATINGBALL_UPDATE_API_URL");
    const std::initializer_list<const char *> cases = {
#ifndef Q_OS_WIN
        "",
#else
        " ",
#endif
        "not a URL", "https://example.com/latest", "http://localhost.example/latest",
        "http://user@127.0.0.1/latest", "http://127.0.0.1/latest#fragment", "file:///latest"
    };
    for (const auto *invalid : cases) {
        clearSettings();
        qputenv("FLOATINGBALL_UPDATE_API_URL", invalid);
        ReleaseUpdateChecker checker;
        checker.checkNow();
        pump(5);
        check(checker.status() == Status::Error, "explicit invalid endpoint fails closed");
        check(checker.findChild<QNetworkAccessManager *>()->findChildren<QNetworkReply *>().isEmpty(),
              "invalid endpoint creates no network reply or public fallback");
        check(!settings().contains("updates/lastCheckUnix"), "invalid endpoint does not throttle later recovery");
    }
    qputenv("FLOATINGBALL_UPDATE_API_URL", previous);
}

void basicAndPersistence()
{
    clearSettings();
    check(QStandardPaths::isTestModeEnabled(), "manual loopback checks run safely in standard-path test mode");
    Server server;
    server.json();
    QByteArray saved;
    {
        ReleaseUpdateChecker checker;
        int changes = 0;
        QObject::connect(&checker, &ReleaseUpdateChecker::changed, [&] { ++changes; });
        check(checker.status() == Status::Idle && !checker.latest(), "empty cache starts Idle");
        check(checker.autoCheckUpdates(), "automatic checking defaults true");
        pump();
        check(server.requests.empty(), "constructor performs no network request");
        for (auto *timer : checker.findChildren<QTimer *>())
            check(!timer->isActive(), "constructor starts no timer");
        auto *manager = checker.findChild<QNetworkAccessManager *>();
        check(manager && manager->isStrictTransportSecurityEnabled(), "HSTS enabled");
        check(manager->redirectPolicy() == QNetworkRequest::NoLessSafeRedirectPolicy, "redirect downgrade protection");
        qputenv("FLOATINGBALL_DISABLE_UPDATE_CHECK", "1");
        checker.checkNow();
        checker.checkNow();
        auto *reply = manager->findChild<QNetworkReply *>();
        check(reply && reply->request().transferTimeout() == 12000, "12 second transfer timeout");
        check(reply->request().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() ==
              QNetworkRequest::NoLessSafeRedirectPolicy, "request enforces safe redirects");
        finish(checker, Status::Available);
        check(server.requests.size() == 1, "in-flight requests coalesce; manual bypasses disable env");
        const auto request = server.requests.back().toLower();
        check(request.startsWith("get /latest "), "loopback override used");
        check(request.contains("accept: application/vnd.github+json"), "GitHub media header");
        check(request.contains("x-github-api-version: 2022-11-28"), "GitHub API header");
        const auto userAgent = "\r\nUser-Agent: FloatingBall/" + checker.currentVersion().toUtf8() + " (Desktop)\r\n";
        check(server.requests.back().contains(userAgent), "exact full desktop User-Agent header");
        check(changes == 2 && checker.available() && !checker.critical() && !checker.ignored(), "available state and notifications");
        saved = settings().value("updates/cache").toByteArray();
        check(!saved.isEmpty() && settings().value("updates/cache").metaType().id() == QMetaType::QByteArray,
              "cache persisted as JSON QByteArray");
        check(ReleaseUpdate::deserialize({saved.constData(), static_cast<size_t>(saved.size())}).has_value(), "cache is valid core serialization");
        checker.ignore();
        check(checker.available() && checker.ignored(), "ignore hides notice without discarding release");
        check(settings().value("updates/ignoredTag").toString() == "v999.0.0", "tag-specific ignore persisted");
        checker.setAutoCheckUpdates(false);
        check(!checker.autoCheckUpdates(), "preference persists false");
    }
    {
        ReleaseUpdateChecker checker;
        check(checker.status() == Status::Available && checker.available() && checker.ignored(), "offline release and ignore survive recreation");
        check(!checker.autoCheckUpdates(), "preference survives recreation");
        checker.restore();
        check(!checker.ignored() && !settings().contains("updates/ignoredTag"), "restore removes persisted ignore");
        // A profile restore can alter settings independently of the checker setter.
        settings().setValue("updates/autoCheckUpdates", true);
        check(checker.autoCheckUpdates(), "preference reads restored settings immediately");
        settings().setValue("updates/autoCheckUpdates", false);
        check(!checker.autoCheckUpdates(), "preference observes imported false");
        UrlCapture capture;
        QDesktopServices::setUrlHandler("https", &capture, "capture");
        checker.openReleasePage();
        QDesktopServices::unsetUrlHandler("https");
        check(capture.url.toString() == "https://github.com/keithxc/floatingball/releases/tag/v999.0.0", "opens validated release URL");
        check(settings().value("updates/cache").toByteArray() == saved, "restore preserves offline metadata");
    }
    qunsetenv("FLOATINGBALL_DISABLE_UPDATE_CHECK");
}

void etagsAndFailures()
{
    clearSettings();
    Server server;
    server.json();
    ReleaseUpdateChecker checker;
    run(checker, Status::Available);
    const QByteArray saved = settings().value("updates/cache").toByteArray();
    server.serve = [](QTcpSocket *socket, const QByteArray &request) {
        check(request.toLower().contains("if-none-match: \"release-one\""), "validated ETag accompanies good cache");
        Server::respond(socket, 304);
    };
    run(checker, Status::Available);
    check(settings().value("updates/cache").toByteArray() == saved, "304 preserves paired cache");
    for (const auto code : {500, 429, 404}) {
        server.serve = [code](QTcpSocket *socket, const QByteArray &) { Server::respond(socket, code, "failure"); };
        run(checker, Status::Error);
        check(checker.available() && checker.latest()->tag == "v999.0.0", "HTTP failure retains available offline release");
        check(settings().value("updates/cache").toByteArray() == saved, "HTTP failure leaves cache on disk");
    }
    for (const auto &body : {QByteArray("{invalid"), QByteArray("[]"), QByteArray("{}")}) {
        server.json(body);
        run(checker, Status::Error);
        check(checker.available() && settings().value("updates/cache").toByteArray() == saved,
              "invalid response retains memory and persisted cache");
    }
    server.json(releaseJson("v1000.0.0"), "W/\"release-two\"");
    checker.ignore();
    run(checker, Status::Available);
    check(!checker.ignored() && checker.latest()->tag == "v1000.0.0", "ignore applies only to one release tag");
    check(settings().value("updates/etag").toByteArray() == "W/\"release-two\"", "weak ETag accepted");
    server.json(releaseJson(), "\"bad\" trailing");
    run(checker, Status::Available);
    check(!settings().contains("updates/etag"), "malformed response ETag discarded");
    server.serve = [](QTcpSocket *socket, const QByteArray &request) {
        check(!request.toLower().contains("if-none-match:"), "no malformed ETag reflected into request");
        Server::respond(socket, 304);
    };
    run(checker, Status::Error);
    check(checker.available(), "unpaired 304 retains cache but is an error");

    clearSettings();
    settings().setValue("updates/cache", QByteArray("invalid"));
    settings().setValue("updates/etag", QByteArray("\"orphan\""));
    settings().setValue("updates/lastCheckUnix", QDateTime::currentSecsSinceEpoch());
    ReleaseUpdateChecker corrupt;
    check(!corrupt.latest(), "invalid cache not loaded");
    for (const auto *key : {"cache", "etag", "etagEndpoint", "lastCheckUnix"})
        check(!settings().contains(QStringLiteral("updates/") + QLatin1String(key)), "corrupt cache removes recovery blockers");
    run(corrupt, Status::Error);
    check(!corrupt.latest(), "orphan ETag cannot legitimize 304");
    for (const QByteArray &bad : {QByteArray("plain"), QByteArray("\"a\"\r\nInjected: x"),
                                QByteArray("W/\"unfinished"), QByteArray(1025, 'x')}) {
        seed(cachedRelease(), bad);
        ReleaseUpdateChecker invalidTag;
        run(invalidTag, Status::Error);
        check(invalidTag.available(), "invalid persisted ETag does not discard valid cache");
    }
    clearSettings();
    settings().setValue("updates/cache", QByteArray(cap + 1, 'x'));
    settings().setValue("updates/etag", QByteArray("\"oversized\""));
    settings().setValue("updates/lastCheckUnix", QDateTime::currentSecsSinceEpoch());
    ReleaseUpdateChecker oversizedCache;
    check(!oversizedCache.latest(), "oversized persisted cache rejected");
    check(!settings().contains("updates/cache") && !settings().contains("updates/etag") &&
          !settings().contains("updates/lastCheckUnix"), "oversized cache also clears validators and throttle");
}

void endpointIsolation()
{
    clearSettings();
    Server first;
    first.json();
    const auto firstUrl = qgetenv("FLOATINGBALL_UPDATE_API_URL");
    auto localhost = firstUrl;
    localhost.replace("127.0.0.1", "localhost");
    qputenv("FLOATINGBALL_UPDATE_API_URL", localhost);
    ReleaseUpdateChecker checker;
    checker.checkNow();
    auto *manager = checker.findChild<QNetworkAccessManager *>();
    auto *reply = manager->findChild<QNetworkReply *>();
    check(reply && reply->request().url().host() == "127.0.0.1", "localhost is pinned to numeric loopback");
    finish(checker, Status::Available);
    check(first.requests.size() == 1, "localhost reaches the isolated loopback listener");
    check(settings().value("updates/etagEndpoint").toString() == QString::fromLatin1(firstUrl), "validator stores normalized endpoint");
    Server second;
    const auto unpaired = [](QTcpSocket *socket, const QByteArray &request) {
        check(!request.toLower().contains("if-none-match:"), "changed endpoint receives no foreign validator");
        Server::respond(socket, 304);
    };
    second.serve = unpaired;
    run(checker, Status::Error);
    check(checker.available(), "unpaired 304 retains offline release without accepting it as success");
    {
        ReleaseUpdateChecker restarted;
        run(restarted, Status::Error);
    }
    second.json(releaseJson("v1000.0.0"), "\"second\"");
    run(checker, Status::Available);
    second.serve = [](QTcpSocket *socket, const QByteArray &request) {
        check(request.toLower().contains("if-none-match: \"second\""), "new endpoint uses its own validator");
        Server::respond(socket, 304);
    };
    {
        ReleaseUpdateChecker restarted;
        run(restarted, Status::Available);
    }
    qputenv("FLOATINGBALL_UPDATE_API_URL", firstUrl);
    first.serve = unpaired;
    run(checker, Status::Error);
    const auto count = first.requests.size() + second.requests.size();
    invalidEndpointOverrides();
    check(first.requests.size() + second.requests.size() == count, "invalid overrides send no loopback requests either");
    qputenv("FLOATINGBALL_UPDATE_API_URL", firstUrl);
    clearSettings();
    seed(cachedRelease(), "\"legacy-unscoped\"");
    settings().remove("updates/etagEndpoint");
    ReleaseUpdateChecker unscoped;
    run(unscoped, Status::Error);
}

void perTagDismissal()
{
    clearSettings();
    auto first = cachedRelease();
    auto second = first;
    second.tag = "v1000.0.0";
    second.url = "https://github.com/keithxc/floatingball/releases/tag/v1000.0.0";
    settings().setValue("updates/ignoredTag", QString::fromStdString(first.tag));
    seed(second);
    {
        ReleaseUpdateChecker checker;
        checker.restore();
        check(settings().value("updates/ignoredTag").toString() == "v999.0.0", "restore of a new tag preserves old dismissal");
        checker.ignore();
        check(checker.ignored(), "second tag can be dismissed independently");
    }
    seed(first);
    {
        ReleaseUpdateChecker checker;
        check(checker.ignored(), "old legacy dismissal survives ignoring another tag");
        checker.restore();
        checker.restore();
        check(!checker.ignored(), "restore removes just the current tag and is idempotent");
    }
    seed(second);
    {
        ReleaseUpdateChecker checker;
        check(checker.ignored(), "restoring first tag preserves second dismissal after restart");
    }
    second.urgency = ReleaseUpdate::Urgency::Critical;
    seed(second);
    ReleaseUpdateChecker critical;
    const auto before = settings().value("updates/ignoredTags");
    check(critical.critical() && !critical.ignored(), "critical escalation overrides persisted per-tag dismissal");
    critical.ignore();
    check(!critical.ignored() && settings().value("updates/ignoredTags") == before, "critical ignore never writes dismissal");
}

void criticalAndCurrent()
{
    clearSettings();
    auto critical = cachedRelease(ReleaseUpdate::Urgency::Critical);
    seed(critical);
    settings().setValue("updates/ignoredTag", "v999.0.0");
    ReleaseUpdateChecker checker;
    check(checker.critical() && checker.available() && !checker.ignored(), "critical ignores stale suppression");
    checker.ignore();
    check(!checker.ignored(), "critical update cannot be ignored");
    checker.restore();
    checker.ignore();
    check(!settings().contains("updates/ignoredTag"), "critical ignore writes no setting");
    clearSettings();
    Server server;
    server.json(releaseJson("v" + checker.currentVersion()));
    ReleaseUpdateChecker current;
    run(current, Status::Current);
    check(!current.available() && !current.critical() && !current.ignored(), "equal installed version is Current");
    ReleaseUpdateChecker reloaded;
    check(reloaded.status() == Status::Current, "current cache survives restart");
}

void redirectsAndLimits()
{
    clearSettings();
    Server server;
    server.serve = [](QTcpSocket *socket, const QByteArray &request) {
        if (request.startsWith("GET /latest ")) Server::respond(socket, 302, {}, "Location: /redirected\r\n");
        else {
            check(request.startsWith("GET /redirected "), "relative safe redirect followed");
            Server::respond(socket, 200, releaseJson());
        }
    };
    ReleaseUpdateChecker checker;
    run(checker, Status::Available);
    check(server.requests.size() == 2, "redirect causes exactly two loopback requests");
    QByteArray exact = releaseJson();
    exact.append(QByteArray(cap - exact.size(), ' '));
    server.json(exact);
    run(checker, Status::Available);
    check(checker.latest()->tag == "v999.0.0", "exactly 1 MiB accepted");
    const auto saved = settings().value("updates/cache").toByteArray();
    int streamed = 0;
    bool completed = false;
    const int disconnectedBefore = server.disconnected;
    server.serve = [&](QTcpSocket *socket, const QByteArray &) {
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n");
        auto *timer = new QTimer(socket);
        timer->setInterval(1);
        QObject::connect(timer, &QTimer::timeout, socket, [&, socket, timer] {
            if (socket->state() != QAbstractSocket::ConnectedState) { timer->stop(); return; }
            const QByteArray block(32768, 'x');
            socket->write(QByteArray::number(block.size(), 16) + "\r\n" + block + "\r\n");
            streamed += block.size();
            if (streamed >= 4 * cap) {
                completed = true;
                socket->write("0\r\n\r\n");
                timer->stop();
                socket->disconnectFromHost();
            }
        });
        timer->start();
    };
    run(checker, Status::Error);
    check(waitFor([&] { return server.disconnected > disconnectedBefore; }), "overflow closes peer connection");
    check(streamed > cap && streamed < 4 * cap && !completed, "stream aborts before producer completes");
    check(checker.available() && settings().value("updates/cache").toByteArray() == saved, "overflow preserves offline cache");
}

QByteArray gzip(const QByteArray &plain)
{
    // qCompress wraps raw DEFLATE in size+zlib headers. Reframe it as gzip so
    // the fixture needs no direct zlib link or generated external asset.
    const QByteArray compressed = qCompress(plain, 9);
    QByteArray result = QByteArray::fromHex("1f8b0800000000000003");
    result += compressed.mid(6, compressed.size() - 10);
    quint32 crc = 0xffffffff;
    for (unsigned char c : plain) {
        crc ^= c;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    const auto append32 = [&result](quint32 value) {
        for (int i = 0; i < 4; ++i) result += static_cast<char>((value >> (8 * i)) & 0xff);
    };
    append32(~crc);
    append32(static_cast<quint32>(plain.size()));
    return result;
}

void decompressedLimit()
{
    clearSettings();
    Server server;
    QByteArray exact = releaseJson();
    exact.append(QByteArray(cap - exact.size(), ' '));
    QByteArray wire = gzip(exact);
    server.serve = [&](QTcpSocket *socket, const QByteArray &request) {
        check(request.toLower().contains("accept-encoding:"), "Qt advertises compression support");
        Server::respond(socket, 200, wire, "Content-Encoding: gzip\r\n");
    };
    ReleaseUpdateChecker checker;
    run(checker, Status::Available);
    const auto saved = settings().value("updates/cache").toByteArray();
    wire = gzip(exact + ' ');
    check(wire.size() < 4096, "compressed overflow fixture is small on wire");
    run(checker, Status::Error);
    check(checker.available() && settings().value("updates/cache").toByteArray() == saved,
          "decompressed 1 MiB cap preserves prior cache");
}

void automaticGatingAndThrottle()
{
    clearSettings();
    Server server;
    server.json();
    {
        ReleaseUpdateChecker initiallyDisabled;
        initiallyDisabled.startBackgroundChecks();
        initiallyDisabled.maybeAutoCheck();
        for (auto *timer : initiallyDisabled.findChildren<QTimer *>())
            check(!timer->isActive(), "standard-path test mode prevents automated timers");
        pump(5);
        check(server.requests.empty() && initiallyDisabled.status() == Status::Idle,
              "test mode blocks automation even with loopback override and ordinary QCoreApplication");
        TestMode normal(false);
        initiallyDisabled.setAutoCheckUpdates(true);
        check(timerWithInterval(initiallyDisabled, 3500)->isActive() &&
              timerWithInterval(initiallyDisabled, 12 * 3600 * 1000)->isActive(),
              "same preference resumes scheduling after initially disabled startup");
        initiallyDisabled.setAutoCheckUpdates(false);
    }
    clearSettings();
    // QCoreApplication cannot activate a real QPA backend. QSettings stays pinned
    // to the disposable INI directory while only this automatic-check scope opts out.
    TestMode normal(false);
    for (const auto &platform : {"offscreen", "minimal", "test", "offscreen:fontengine=freetype"}) {
        qputenv("QT_QPA_PLATFORM", platform);
        ReleaseUpdateChecker checker;
        checker.startBackgroundChecks();
        checker.maybeAutoCheck();
        for (auto *timer : checker.findChildren<QTimer *>())
            check(!timer->isActive(), "headless QPA prevents automated timers, even with endpoint override");
        pump(5);
        check(server.requests.empty(), "headless QPA prevents automated request");
    }
    qunsetenv("QT_QPA_PLATFORM");
    qputenv("FLOATINGBALL_DISABLE_UPDATE_CHECK", "1");
    {
        ReleaseUpdateChecker checker;
        checker.startBackgroundChecks();
        checker.maybeAutoCheck();
        pump(5);
        check(server.requests.empty(), "disable env prevents automated requests");
        for (auto *timer : checker.findChildren<QTimer *>())
            check(!timer->isActive(), "disable env prevents automated timers");
    }
    qunsetenv("FLOATINGBALL_DISABLE_UPDATE_CHECK");
    ReleaseUpdateChecker checker;
    checker.setAutoCheckUpdates(false);
    checker.startBackgroundChecks();
    checker.maybeAutoCheck();
    check(server.requests.empty(), "disabled preference prevents automated requests");
    settings().setValue("updates/autoCheckUpdates", QStringLiteral("true"));
    settings().sync();
    checker.setAutoCheckUpdates(true);
    check(settings().value("updates/autoCheckUpdates").metaType().id() == QMetaType::QString,
          "profile-written preference is not redundantly overwritten by setter");
    auto *startup = timerWithInterval(checker, 3500);
    auto *periodic = timerWithInterval(checker, 12 * 3600 * 1000);
    check(startup->isActive() && startup->isSingleShot(), "enabling starts 3500ms single-shot delay");
    check(periodic->isActive() && !periodic->isSingleShot(), "12 hour periodic timer armed");
    pump(75);
    checker.startBackgroundChecks();
    check(server.requests.empty(), "startup delay does not check immediately");
    check(waitFor([&] { return server.requests.size() == 1 && checker.status() != Status::Checking; }, 4500), "real startup timer triggers async request");
    check(!startup->isActive() && periodic->isActive(), "startup consumed; periodic retained");
    checker.maybeAutoCheck();
    check(QMetaObject::invokeMethod(periodic, "timeout", Qt::DirectConnection), "exercise production periodic callback");
    pump();
    check(server.requests.size() == 1, "startup and periodic callbacks honor six-hour throttle");
    run(checker, Status::Available);
    check(server.requests.size() == 2, "manual check bypasses throttle");
    settings().setValue("updates/lastCheckUnix", QDateTime::currentSecsSinceEpoch() - 6 * 3600 - 1);
    QMetaObject::invokeMethod(periodic, "timeout", Qt::DirectConnection);
    finish(checker, Status::Available);
    check(server.requests.size() == 3, "periodic checks again after six-hour threshold");
    checker.setAutoCheckUpdates(false);
    check(!startup->isActive() && !periodic->isActive(), "preference disables automated timers");
    settings().setValue("updates/lastCheckUnix", 0);
    checker.maybeAutoCheck();
    pump();
    check(server.requests.size() == 3, "restored preference gates automated callbacks");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    run(checker, Status::Available);
    check(server.requests.size() == 4, "manual check works with offscreen and disabled preference");
    qunsetenv("QT_QPA_PLATFORM");
    clearSettings();
    settings().setValue("updates/cache", QByteArray("corrupt"));
    settings().setValue("updates/etag", QByteArray("\"stale\""));
    settings().setValue("updates/lastCheckUnix", QDateTime::currentSecsSinceEpoch());
    ReleaseUpdateChecker recovered;
    recovered.maybeAutoCheck();
    check(recovered.status() == Status::Checking, "corrupt cache clears recent throttle for immediate startup recovery");
    finish(recovered, Status::Available);
    check(server.requests.size() == 5, "recovery performs one loopback request immediately");
}

void deadlines()
{
    clearSettings();
    Server server;
    seed(cachedRelease(), "\"offline\"");
    ReleaseUpdateChecker checker;
    const auto saved = settings().value("updates/cache").toByteArray();
    server.serve = [](QTcpSocket *, const QByteArray &) { /* No headers or response. */ };
    QElapsedTimer elapsed;
    elapsed.start();
    run(checker, Status::Error, 14500);
    check(elapsed.elapsed() >= 10500 && elapsed.elapsed() < 14500, "silent peer times out near twelve seconds");
    check(waitFor([&] { return server.disconnected >= 1; }), "silent peer connection aborted");
    check(checker.available() && settings().value("updates/cache").toByteArray() == saved, "timeout preserves offline state");
    int trickles = 0;
    server.serve = [&](QTcpSocket *socket, const QByteArray &) {
        socket->write("HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\n");
        auto *timer = new QTimer(socket);
        timer->setInterval(200);
        QObject::connect(timer, &QTimer::timeout, socket, [&, socket, timer] {
            if (socket->state() != QAbstractSocket::ConnectedState) { timer->stop(); return; }
            socket->write(" ");
            ++trickles;
        });
        timer->start();
    };
    elapsed.restart();
    run(checker, Status::Error, 14500);
    check(trickles > 20 && elapsed.elapsed() < 14500, "fixed deadline defeats active slow trickle");
    check(waitFor([&] { return server.disconnected >= 2; }), "trickling peer connection aborted");
    check(checker.available() && settings().value("updates/cache").toByteArray() == saved, "slow response preserves cache");
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(QStringLiteral("0.4.0"));
    const QString root = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QCoreApplication::applicationDirPath();
    check(QDir().mkpath(root), "create isolated test output root");
    QTemporaryDir directory(QDir(root).filePath("release-update-network-XXXXXX"));
    check(directory.isValid(), "isolated settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.path());
    TestMode testMode(true);
    qputenv("FLOATINGBALL_UPDATE_API_URL", "invalid-offline-guard");
    qunsetenv("QT_QPA_PLATFORM");
    qunsetenv("FLOATINGBALL_DISABLE_UPDATE_CHECK");
    offlineState();
    offlinePolicies();
    invalidEndpointOverrides();
    perTagDismissal();
    const bool offlineOnly = app.arguments().contains(QStringLiteral("--offline"));
    if (!offlineOnly) {
        basicAndPersistence();
        etagsAndFailures();
        endpointIsolation();
        criticalAndCurrent();
        redirectsAndLimits();
        decompressedLimit();
        automaticGatingAndThrottle();
        deadlines();
    }
    clearSettings();
    auto *first = ReleaseUpdateChecker::instance();
    check(first && first == ReleaseUpdateChecker::instance() && first->parent() == &app, "singleton belongs to application");
    delete first;
    auto *second = ReleaseUpdateChecker::instance();
    check(second && second->status() == Status::Idle, "singleton recreated after lifetime ends");
    delete second;
    qunsetenv("FLOATINGBALL_UPDATE_API_URL");
    QTextStream(stdout) << (offlineOnly ? "release update offline: " : "release update network: ")
                        << checks << " checks passed\n";
    return 0;
}

#include "release-update-network-test.moc"
