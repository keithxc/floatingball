// Pure helpers only: no native watchers, UI, audio device queries or lock calls.
#include "systemstatus_mac_state_p.h"
#include "systemstatus_mac_delivery_p.h"
#include "systemstatus_mac_wifi_p.h"
#include "systemstatus_mac_media_p.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QTemporaryDir>
#include <limits>
#include <thread>
#include <atomic>

#define CHECK(condition) do { if (!(condition)) { qCritical() << "Failed:" << #condition << "line" << __LINE__; return 1; } } while (false)
using namespace SystemStatusMac::Private;

static bool execSql(sqlite3 *db, const char *sql)
{
    return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}
static bool createSchema(sqlite3 *db)
{
    return execSql(db, "CREATE TABLE app(app_id INTEGER PRIMARY KEY, identifier TEXT);"
                       "CREATE TABLE record(rec_id INTEGER PRIMARY KEY, app_id INTEGER, delivered_date REAL, data BLOB);"
                       "INSERT INTO app VALUES(1,'test.status');");
}
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString root = qEnvironmentVariable("NATIVE_STATUS_TEST_TMP_ROOT");
    CHECK(!root.isEmpty() && QDir(root).exists());
    QTemporaryDir temporary(root + QStringLiteral("/native-status-XXXXXX"));
    CHECK(temporary.isValid());
    const QString path = temporary.filePath(QStringLiteral("db"));
    sqlite3 *db = nullptr;
    CHECK(sqlite3_open(QFile::encodeName(path).constData(), &db) == SQLITE_OK);
    CHECK(createSchema(db));
    const auto seed = readDbPage(path, -1);
    CHECK(seed.ok && seed.seed && seed.cursor == 0 && seed.records.isEmpty());
    CHECK(execSql(db, "BEGIN"));
    sqlite3_stmt *insert = nullptr;
    CHECK(sqlite3_prepare_v2(db, "INSERT INTO record VALUES(?,1,2000,?)", -1, &insert, nullptr) == SQLITE_OK);
    const QByteArray payload("bounded notification fixture");
    for (int i = 1; i <= 31; ++i) {
        CHECK(sqlite3_bind_int(insert, 1, i) == SQLITE_OK);
        CHECK(sqlite3_bind_blob(insert, 2, payload.constData(), payload.size(), SQLITE_TRANSIENT) == SQLITE_OK);
        CHECK(sqlite3_step(insert) == SQLITE_DONE);
        CHECK(sqlite3_reset(insert) == SQLITE_OK);
    }
    sqlite3_finalize(insert);
    CHECK(execSql(db, "COMMIT"));
    const auto first = readDbPage(path, seed.cursor, seed.identity);
    CHECK(first.ok && !first.seed && first.more && first.cursor == 24 && first.records.size() == 24);
    const auto second = readDbPage(path, first.cursor, first.identity);
    CHECK(second.ok && !second.more && second.cursor == 31 && second.records.size() == 7);
    CHECK(second.records.first().recId == 25); // No gap after a full page.
    const auto history = readDbPage(path, -1);
    CHECK(history.ok && history.seed && history.records.size() == 12 && history.cursor == 31);
    CHECK(history.records.first().recId == 31 && history.records.last().recId == 20);

    CHECK(execSql(db, "BEGIN EXCLUSIVE"));
    const auto locked = readDbPage(path, 24, first.identity);
    CHECK(!locked.ok && locked.records.isEmpty());
    CHECK(execSql(db, "ROLLBACK"));
    CHECK(readDbPage(path, 24, first.identity).records.first().recId == 25);
    CHECK(execSql(db, "ALTER TABLE app RENAME TO unavailable_app"));
    CHECK(!readDbPage(path, 24, first.identity).ok); // MAX alone cannot commit a page.
    CHECK(execSql(db, "ALTER TABLE unavailable_app RENAME TO app"));

    // Small, bounded fixtures verify admission and page budget without resource pressure.
    CHECK(execSql(db, "DELETE FROM record; INSERT INTO record VALUES(1,1,2000,zeroblob(262145));"
                       "INSERT INTO record VALUES(2,1,2000,zeroblob(262144));"
                       "INSERT INTO record VALUES(3,1,2000,zeroblob(262144));"
                       "INSERT INTO record VALUES(4,1,2000,zeroblob(262144));"
                       "INSERT INTO record VALUES(5,1,2000,zeroblob(262144));"
                       "INSERT INTO record VALUES(6,1,2000,zeroblob(262144));"));
    const auto bounded = readDbPage(path, 0, seed.identity);
    CHECK(bounded.ok && bounded.more && bounded.cursor == 5 && bounded.records.size() == 5);
    CHECK(bounded.records.first().plistBytes.isEmpty() && bounded.records.last().plistBytes.size() == 262144);
    const auto deferred = readDbPage(path, bounded.cursor, bounded.identity);
    CHECK(deferred.ok && !deferred.more && deferred.cursor == 6 && deferred.records.size() == 1);
    CHECK(deferred.records.first().recId == 6 && deferred.records.first().plistBytes.size() == 262144);
    qsizetype bytes = 0;
    for (const auto &r : bounded.records) bytes += r.plistBytes.size();
    CHECK(bytes == 1048576);
    const auto rebuilt = readDbPage(path, 31, second.identity);
    CHECK(rebuilt.ok && rebuilt.seed && rebuilt.cursor == 6);
    sqlite3_close(db);
    CHECK(QFile::rename(path, path + QStringLiteral(".old")));
    CHECK(sqlite3_open(QFile::encodeName(path).constData(), &db) == SQLITE_OK);
    CHECK(createSchema(db));
    CHECK(execSql(db, "INSERT INTO record VALUES(50,1,2000,NULL)"));
    sqlite3_close(db);
    const auto replaced = readDbPage(path, 6, rebuilt.identity);
    CHECK(replaced.ok && replaced.seed && replaced.cursor == 50);
    CHECK(!readDbPage(temporary.filePath(QStringLiteral("missing")), -1).ok);

    const QString filePath = temporary.filePath(QStringLiteral("focus"));
    QFile file(filePath);
    CHECK(file.open(QIODevice::WriteOnly));
    CHECK(file.write("{}") == 2); file.close();
    CHECK(readRegularFile(filePath, 2) == QByteArray("{}"));
    CHECK(readRegularFile(filePath, 1).isEmpty());
    CHECK(readRegularFile(temporary.path(), 32).isEmpty());
    const QString fifo = temporary.filePath(QStringLiteral("empty-fixture-pipe"));
    CHECK(mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
    CHECK(readRegularFile(fifo, 32).isEmpty());
    CHECK(!validDeliveredDate(std::numeric_limits<double>::infinity()));
    CHECK(!validDeliveredDate(std::numeric_limits<double>::quiet_NaN()));
    CHECK(!validDeliveredDate(std::numeric_limits<double>::max()));
    CHECK(validDeliveredDate(2000));
    CHECK(!badgeIncreased(QString(), QStringLiteral("1"), false));
    CHECK(badgeIncreased(QString(), QStringLiteral("1"), true));
    CHECK(!badgeIncreased(QStringLiteral("3"), QStringLiteral("2"), true));
    CHECK(badgeIncreased(QStringLiteral("2"), QStringLiteral("3"), true));

    CHECK(!badgeRemoved(QStringLiteral("3"), QString(), false));
    CHECK(badgeRemoved(QStringLiteral("3"), QString(), true));
    CHECK(!badgeRemoved(QStringLiteral("3"), QStringLiteral("2"), true));
    WifiIdentity choice;
    addWifiCandidate(choice, QStringLiteral("fixture-ap-a"), 16, -45);
    CHECK(matchesWifi(choice, QStringLiteral("fixture-ap-a"), 16));
    CHECK(!matchesWifi(choice, QStringLiteral("fixture-ap-b"), 16));
    CHECK(!matchesWifi(choice, QStringLiteral("fixture-ap-a"), 1));
    addWifiCandidate(choice, QStringLiteral("fixture-ap-b"), 1, -40);
    CHECK(!choice.usable());
    @autoreleasepool {
        CHECK(mediaArtist([NSNull null], @"Album") == QStringLiteral("Album"));
        CHECK(mediaArtist(@42, [NSNull null]).isEmpty());
        CHECK(mediaArtist(@"Artist", @"Album") == QStringLiteral("Artist"));
    }

    int delivered = 0;
    auto *context = new QObject;
    auto delivery = std::make_shared<Delivery>(context);
    std::thread worker([delivery, &delivered] { delivery->post([&delivered](QObject *) { ++delivered; }); });
    worker.join();
    QCoreApplication::processEvents();
    CHECK(delivered == 1);
    delete context;
    std::thread lateWorker([delivery, &delivered] { delivery->post([&delivered](QObject *) { ++delivered; }); });
    lateWorker.join();
    QCoreApplication::processEvents();
    CHECK(delivered == 1); // Teardown before posting is safe; receiver never resolved by worker.
    QObject survivingContext;
    auto stoppedDelivery = std::make_shared<Delivery>(&survivingContext);
    auto alive = std::make_shared<std::atomic<bool>>(true);
    stoppedDelivery->post([alive, &delivered](QObject *) { if (alive->load()) ++delivered; });
    alive->store(false);
    QCoreApplication::processEvents();
    CHECK(delivered == 1);
    qInfo() << "native-status pure helper checks passed";
    return 0;
}
