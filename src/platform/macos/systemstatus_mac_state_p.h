#pragma once
#include <QByteArray>
#include <QFile>
#include <QString>
#include <QList>
#include <QElapsedTimer>
#include <sqlite3.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cmath>

namespace SystemStatusMac::Private {
inline QByteArray readRegularFile(const QString &path, int cap)
{
    if (cap < 0) return {};
    const int fd = open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    struct stat st{};
    QByteArray data;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0 && st.st_size <= cap) {
        char buf[8192];
        while (data.size() <= cap) {
            const ssize_t n = read(fd, buf, qMin<qsizetype>(sizeof(buf), cap + 1 - data.size()));
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) { data.clear(); break; }
            if (n == 0) break;
            data.append(buf, n);
        }
        if (data.size() > cap) data.clear();
    }
    close(fd);
    return data;
}
inline bool validDeliveredDate(double date)
{
    // Keep both conversion and QDateTime's millisecond representation in range.
    return std::isfinite(date) && date > 1000 && date < 253402300799.0 - 978307200.0;
}
inline bool badgeIncreased(const QString &previous, const QString &current, bool initialized)
{
    if (!initialized || current.isEmpty()) return false;
    if (previous.isEmpty()) return true;
    bool a = false, b = false;
    const qlonglong oldCount = previous.toLongLong(&a), newCount = current.toLongLong(&b);
    return a && b && newCount > oldCount;
}
inline bool badgeRemoved(const QString &previous, const QString &current, bool observed)
{
    return observed && !previous.isEmpty() && current.isEmpty();
}
struct DbIdentity {
    quint64 device = 0, inode = 0;
    bool operator==(const DbIdentity &o) const { return device == o.device && inode == o.inode; }
};
inline DbIdentity dbIdentity(const QString &path)
{
    struct stat st{};
    if (stat(QFile::encodeName(path).constData(), &st) || !S_ISREG(st.st_mode)) return {};
    return {quint64(st.st_dev), quint64(st.st_ino)};
}
struct RawRecord {
    qint64 recId = 0;
    QString bundleId;
    double deliveredDate = 0;
    QByteArray plistBytes;
};
struct DbPage {
    bool ok = false, seed = false, more = false;
    qint64 cursor = -1;
    DbIdentity identity;
    QList<RawRecord> records;
};
// One read transaction: MAX, generation detection and page all see the same snapshot.
// A rejected payload is still a consumed row. Errors commit no caller state.
inline DbPage readDbPage(const QString &path, qint64 cursor, DbIdentity previous = {})
{
    DbPage page;
    page.identity = dbIdentity(path);
    if (!page.identity.inode) return page;
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(QFile::encodeName(path).constData(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return page;
    }
    sqlite3_busy_timeout(db, 120);
    QElapsedTimer timer; timer.start();
    sqlite3_progress_handler(db, 1000, [](void *p) -> int { return static_cast<QElapsedTimer *>(p)->elapsed() > 250; }, &timer);
    sqlite3_stmt *stmt = nullptr;
    bool success = sqlite3_exec(db, "BEGIN", nullptr, nullptr, nullptr) == SQLITE_OK;
    qint64 maximum = 0;
    if (success) success = sqlite3_prepare_v2(db, "SELECT COALESCE(MAX(rec_id),0) FROM record", -1, &stmt, nullptr) == SQLITE_OK;
    if (success) {
        success = sqlite3_step(stmt) == SQLITE_ROW;
        if (success) maximum = sqlite3_column_int64(stmt, 0);
        if (success) success = sqlite3_step(stmt) == SQLITE_DONE;
    }
    sqlite3_finalize(stmt); stmt = nullptr;
    page.seed = cursor < 0 || maximum < cursor || !(page.identity == previous);
    const int limit = page.seed ? 12 : 24;
    const char *sql = page.seed
        ? "SELECT r.rec_id, CASE WHEN length(a.identifier)<=4096 THEN a.identifier END, r.delivered_date, CASE WHEN length(r.data)<=262144 THEN r.data END FROM record r LEFT JOIN app a ON r.app_id=a.app_id ORDER BY r.rec_id DESC LIMIT ?"
        : "SELECT r.rec_id, CASE WHEN length(a.identifier)<=4096 THEN a.identifier END, r.delivered_date, CASE WHEN length(r.data)<=262144 THEN r.data END FROM record r LEFT JOIN app a ON r.app_id=a.app_id WHERE r.rec_id>? ORDER BY r.rec_id ASC LIMIT ?";
    if (success) success = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK;
    if (success) {
        int binding = 1;
        if (!page.seed) success = sqlite3_bind_int64(stmt, binding++, cursor) == SQLITE_OK;
        success = success && sqlite3_bind_int(stmt, binding, limit) == SQLITE_OK;
    }
    int totalBytes = 0, count = 0;
    bool pageFull = false;
    page.cursor = page.seed ? maximum : cursor;
    if (success) {
        int rc;
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            // Drain the limited statement to verify SQLITE_DONE without moving
            // the live cursor past the first valid blob deferred to the next page.
            if (pageFull) continue;
            const int bytes = sqlite3_column_bytes(stmt, 3);
            if (totalBytes + bytes > 1048576) {
                pageFull = true;
                continue;
            }
            RawRecord row;
            row.recId = sqlite3_column_int64(stmt, 0);
            if (!page.seed) page.cursor = row.recId;
            if (const unsigned char *text = sqlite3_column_text(stmt, 1))
                row.bundleId = QString::fromUtf8(reinterpret_cast<const char *>(text));
            row.deliveredDate = sqlite3_column_double(stmt, 2);
            if (bytes > 0 && bytes <= 262144) {
                const void *blob = sqlite3_column_blob(stmt, 3);
                if (blob) { row.plistBytes = QByteArray(static_cast<const char *>(blob), bytes); totalBytes += bytes; }
            }
            page.records.append(row);
            ++count;
        }
        success = rc == SQLITE_DONE;
    }
    sqlite3_finalize(stmt);
    success = (sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr) == SQLITE_OK) && success;
    sqlite3_close(db);
    page.ok = success && page.identity == dbIdentity(path);
    page.more = !page.seed && (pageFull || count == limit);
    if (!page.ok) page.records.clear();
    return page;
}
}
