#include "services/historyrepository.h"
#include "core/configmanager.h"
#include "platform/desktop.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QtEndian>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace jy::HistoryRepository {

bool compressible(const QString &text)
{
    if (text.size() < compactThreshold / 2) return false;
    constexpr int sample = 4096;
    const auto bytes = qCompress(reinterpret_cast<const uchar *>(text.constData()), sample, 1);
    return !bytes.isEmpty() && bytes.size() < sample * 3 / 4;
}

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("HistoryRepository", text);
}

QString invalid()
{
    return tr("无法读取复制记录，已暂停写入。");
}

// 每次操作在调用线程创建连接。后台保存可能在不同的线程池线程上运行。
struct Connection {
    const QString name = Entry::newId();
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);

    ~Connection()
    {
        db.close();
        db = {};
        QSqlDatabase::removeDatabase(name);
    }

    bool open(const QString &file, QString &error, bool readOnly = false)
    {
        db.setDatabaseName(file);
        db.setConnectOptions(readOnly ? "QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000" : "QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open()) {
            error = db.lastError().text();
            return false;
        }
        if (readOnly) return true;
        QSqlQuery q(db);
        if (!q.exec("PRAGMA secure_delete=ON") || !q.exec("PRAGMA foreign_keys=ON")) {
            error = q.lastError().text();
            return false;
        }
        return true;
    }
};

QString sqlError(const QSqlQuery &q)
{
    return q.lastError().isValid() ? q.lastError().text() : invalid();
}

constexpr int maxDecoded = 256 * 1024;

// 将密文摘要放在 DPAPI 内部，保证只有原记录能使用这个加速副本。
QByteArray compactText(const Entry &entry, const QByteArray &payload, const QByteArray &data)
{
    if (entry.kind() != "text" || data.size() > maxDecoded || !compressible(entry.content)) return {};
    const auto packed = qCompress(data, 1);
    if (packed.isEmpty() || packed.size() > 8192) return {};
    QString ignored;
    return Desktop::protect(QCryptographicHash::hash(payload, QCryptographicHash::Sha256) + packed,
                            false, ignored);
}

QString insertCompact(QSqlDatabase &db, const CompactRows &rows)
{
    if (rows.isEmpty()) return {};
    QSqlQuery q(db);
    if (!q.exec("CREATE TABLE IF NOT EXISTS compact_text("
                "id TEXT PRIMARY KEY REFERENCES contents(id) ON DELETE CASCADE, payload BLOB NOT NULL)")
        || !q.prepare("INSERT OR IGNORE INTO compact_text(id,payload) "
                      "SELECT id,? FROM contents WHERE id=?")) return sqlError(q);
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        q.bindValue(0, it.value());
        q.bindValue(1, it.key());
        if (!q.exec()) return sqlError(q);
    }
    return {};
}

// 仅加密不可变内容。图片去掉 Base64 编码后与正文、路径一起写入二进制字段。
QByteArray encode(const Entry &e, QString &error, QByteArray &compact)
{
    if (!e.deferredKind.isEmpty() || !e.hasData()) {
        error = invalid();
        return {};
    }
    QByteArray data, image;
    QString prefix;
    if (!e.image.isEmpty()) {
        const auto comma = e.image.indexOf(',');
        prefix = e.image.left(comma + 1);
        image = QByteArray::fromBase64(e.image.mid(comma + 1).toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (comma < 0 || image.isEmpty()) {
            error = invalid();
            return {};
        }
    }
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_5);
    out << e.id << e.created << e.content << e.files << prefix << image;
    if (out.status() != QDataStream::Ok) {
        error = invalid();
        return {};
    }
    auto payload = Desktop::protect(data, false, error);
    if (error.isEmpty()) compact = compactText(e, payload, data);
    return payload;
}

bool parsePayload(const QByteArray &bytes, Entry &entry)
{
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_5);
    QString id, prefix;
    QByteArray image;
    in >> id >> entry.created >> entry.content >> entry.files >> prefix >> image;
    if (!image.isEmpty()) entry.image = prefix + QString::fromLatin1(image.toBase64());
    entry.deferredKind.clear();
    return in.status() == QDataStream::Ok && in.atEnd() && entry.id == id && entry.hasData();
}

bool decode(const QByteArray &payload, Entry &entry, QString &error, const QByteArray &compact = {},
            CompactRows *missing = nullptr)
{
    // 密文摘要不一致或加速表损坏时始终回退，不能让副本掩盖正文损坏。
    if (!compact.isEmpty()) {
        QString ignored;
        auto data = Desktop::protect(compact, true, ignored);
        if (data.size() > 36 && data.first(32) == QCryptographicHash::hash(payload, QCryptographicHash::Sha256)
            && qFromBigEndian<quint32>(data.constData() + 32) <= maxDecoded) {
            auto copy = entry;
            if (parsePayload(qUncompress(data.sliced(32)), copy)) {
                entry = std::move(copy);
                return true;
            }
        }
    }
    const auto bytes = Desktop::protect(payload, true, error);
    if (!error.isEmpty()) return false;
    if (!parsePayload(bytes, entry)) {
        error = invalid();
        return false;
    }
    if (missing && compact.isEmpty()) {
        const auto packed = compactText(entry, payload, bytes);
        if (!packed.isEmpty()) missing->insert(entry.id, packed);
    }
    return true;
}

// 仅迁移时遍历所有正文，正常启动只读取加密目录。
bool readRows(QSqlDatabase &db, Entries *items, QString &error, const Entries *verify = nullptr)
{
    QSqlQuery q(db);
    q.setForwardOnly(true);
    if (!q.exec("SELECT id, updated, uses, pinned, payload FROM history "
                "LEFT JOIN contents USING(id) ORDER BY seq DESC")) {
        error = sqlError(q);
        return false;
    }
    qsizetype index = 0;
    while (q.next()) {
        Entry e;
        e.id = q.value(0).toString();
        if (!decode(q.value(4).toByteArray(), e, error)) return false;
        e.updated = q.value(1).toString();
        e.count = q.value(2).toInt();
        e.pinned = q.value(3).toBool();
        if (e.count < 1) {
            error = invalid();
            return false;
        }
        if (verify) {
            if (index >= verify->size() || verify->at(index).json(true) != e.json(true)) {
                error = invalid();
                return false;
            }
            ++index;
        } else {
            e.indexHistory();
            items->append(std::move(e));
        }
    }
    if (q.lastError().isValid()) error = sqlError(q);
    else if (verify && index != verify->size()) error = invalid();
    return error.isEmpty();
}

QString writeCatalog(QSqlDatabase &db, const Entries &items, const QByteArray &revision)
{
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_5);
    out << revision;
    for (const auto &e : items) {
        if (e.fingerprint.size() != 32 || e.bytes < 0) return invalid();
        out << e.id << e.created << e.kind() << e.fingerprint << e.bytes << e.truncatedFrom;
    }
    if (out.status() != QDataStream::Ok) return invalid();
    QString error;
    auto encrypted = Desktop::protect(data, false, error);
    if (!error.isEmpty()) return error;
    QSqlQuery q(db);
    if (!q.prepare("UPDATE state SET catalog=? WHERE id=1")) return sqlError(q);
    q.addBindValue(encrypted);
    if (!q.exec() || q.numRowsAffected() != 1) return sqlError(q);
    return {};
}

QString readCatalog(QSqlDatabase &db, Entries &items, const QByteArray &revision)
{
    QSqlQuery q(db);
    if (!q.exec("SELECT catalog FROM state WHERE id=1") || !q.next()) return sqlError(q);
    QString error;
    const auto data = Desktop::protect(q.value(0).toByteArray(), true, error);
    if (!error.isEmpty()) return error;
    QDataStream in(data);
    in.setVersion(QDataStream::Qt_6_5);
    QByteArray token;
    in >> token;
    if (token != revision) return invalid();
    if (!q.exec("SELECT id, updated, uses, pinned FROM history ORDER BY seq DESC")) return sqlError(q);
    while (q.next()) {
        Entry e;
        in >> e.id >> e.created >> e.deferredKind >> e.fingerprint >> e.bytes >> e.truncatedFrom;
        e.updated = q.value(1).toString();
        e.count = q.value(2).toInt();
        e.pinned = q.value(3).toBool();
        if (in.status() != QDataStream::Ok || e.id != q.value(0).toString() || e.bytes < 0
            || e.count < 1 || e.fingerprint.size() != 32 || e.deferredKind.isEmpty()) return invalid();
        items.append(std::move(e));
    }
    if (q.lastError().isValid()) return sqlError(q);
    return in.atEnd() ? QString{} : invalid();
}

struct Meta {
    qint64 seq = 0;
    QString updated;
    int count = 0;
    bool pinned = false;
};

QString apply(QSqlDatabase &db, const Entries &items)
{
    QSqlQuery q(db);
    if (!q.exec("SELECT id, seq, updated, uses, pinned FROM history")) return sqlError(q);
    QHash<QString, Meta> previous;
    qint64 highest = 0;
    while (q.next()) {
        const auto seq = q.value(1).toLongLong();
        highest = qMax(highest, seq);
        previous.insert(q.value(0).toString(), {seq, q.value(2).toString(), q.value(3).toInt(), q.value(4).toBool()});
    }
    if (q.lastError().isValid()) return sqlError(q);

    QSqlQuery insert(db), update(db);
    CompactRows compressed;
    if (!insert.prepare("INSERT INTO contents(id,payload) VALUES(?,?)")) return sqlError(insert);
    if (!update.prepare("INSERT INTO history(id,seq,updated,uses,pinned) VALUES(?,?,?,?,?) "
                        "ON CONFLICT(id) DO UPDATE SET seq=excluded.seq, updated=excluded.updated, "
                        "uses=excluded.uses, pinned=excluded.pinned")) return sqlError(update);

    // 从最旧一条开始，保留仍有序的序号。只有新收录或移到前面的条目需要新序号。
    qint64 last = 0;
    for (auto it = items.crbegin(); it != items.crend(); ++it) {
        const auto &e = *it;
        const auto old = previous.take(e.id);
        if (!old.seq) {
            QString error;
            QByteArray compact;
            const auto bytes = encode(e, error, compact);
            if (!error.isEmpty()) return error;
            insert.bindValue(0, e.id);
            insert.bindValue(1, bytes);
            if (!insert.exec()) return sqlError(insert);
            if (!compact.isEmpty()) compressed.insert(e.id, compact);
        }
        if (old.seq <= last && highest == std::numeric_limits<qint64>::max()) return invalid();
        last = old.seq > last ? old.seq : ++highest;
        if (old.seq == last && old.updated == e.updated && old.count == e.count && old.pinned == e.pinned) continue;
        update.bindValue(0, e.id);
        update.bindValue(1, last);
        update.bindValue(2, e.updated);
        update.bindValue(3, e.count);
        update.bindValue(4, int(e.pinned));
        if (!update.exec()) return sqlError(update);
    }
    if (!previous.isEmpty()) {
        if (!q.prepare("DELETE FROM contents WHERE id=?")) return sqlError(q);
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
            q.bindValue(0, it.key());
            if (!q.exec()) return sqlError(q);
        }
    }
    return insertCompact(db, compressed);
}

QString schema(QSqlDatabase &db, QByteArray &revision, QByteArray &source, int &version)
{
    QSqlQuery q(db);
    if (!q.exec("PRAGMA user_version") || !q.next()) return sqlError(q);
    version = q.value(0).toInt();
    if (version == 0) {
        // 允许首次创建中断后留下的空库，不接管其它 SQLite 文件。
        if (!q.exec("SELECT 1 FROM sqlite_master LIMIT 1")) return sqlError(q);
        if (q.next() || q.lastError().isValid()) return invalid();
        return {};
    }
    if (version != 1 && version != 2) return tr("复制记录数据库版本不兼容，已暂停写入。");
    if (!q.exec("SELECT revision, source FROM state WHERE id=1") || !q.next()) return sqlError(q);
    revision = q.value(0).toByteArray();
    source = q.value(1).toByteArray();
    return revision.size() == 16 ? QString{} : invalid();
}

QString write(QSqlDatabase &db, const Entries &items, const QByteArray &expected,
              const QByteArray &source, const QByteArray &next)
{
    QByteArray revision, original;
    int version = 0;
    if (const auto err = schema(db, revision, original, version); !err.isEmpty()) return err;
    if (version == 1 || revision != expected) return tr("复制记录已在其他位置更改，请重新启动。");
    QSqlQuery q(db);
    if (revision.isEmpty()) {
        if (!q.exec("CREATE TABLE contents(id TEXT PRIMARY KEY NOT NULL, payload BLOB NOT NULL)")
            || !q.exec("CREATE TABLE history(id TEXT PRIMARY KEY NOT NULL REFERENCES contents(id) ON DELETE CASCADE, "
                       "seq INTEGER NOT NULL UNIQUE CHECK(seq>0), updated TEXT NOT NULL, "
                       "uses INTEGER NOT NULL CHECK(uses>0), pinned INTEGER NOT NULL CHECK(pinned IN (0,1)))")
            || !q.exec("CREATE TABLE state(id INTEGER PRIMARY KEY CHECK(id=1), revision BLOB NOT NULL, source BLOB, catalog BLOB)")
            || !q.exec("PRAGMA user_version=2")) return sqlError(q);
    }
    if (const auto err = apply(db, items); !err.isEmpty()) return err;
    if (!q.prepare("INSERT OR REPLACE INTO state(id,revision,source) VALUES(1,?,?)")) return sqlError(q);
    q.addBindValue(next);
    q.addBindValue(source);
    if (!q.exec()) return sqlError(q);
    if (auto err = writeCatalog(db, items, next); !err.isEmpty()) return err;
    if (!source.isEmpty()) {
        QString error;
        if (!readRows(db, nullptr, error, &items)) return error;
    }
    return {};
}

SnapshotWriter::Result persist(const QString &file, const Entries &items,
                               const QByteArray &revision, const QByteArray &source = {})
{
    QString error;
    if (!revision.isEmpty() && !QFile::exists(file)) return {invalid(), {}};
    Connection c;
    if (!c.open(file, error)) return {error, {}};
    if (!c.db.transaction()) return {c.db.lastError().text(), {}};
    const auto next = QUuid::createUuid().toRfc4122();
    error = write(c.db, items, revision, source, next);
    if (error.isEmpty() && !c.db.commit()) error = c.db.lastError().text();
    if (!error.isEmpty()) {
        c.db.rollback();
        return {error, {}};
    }
    return {{}, next};
}

} // namespace

void cacheCompact(const QString &file, const CompactRows &rows)
{
    if (rows.isEmpty()) return;
    // 仅打开已存在的库，不抢占正在写入的连接。删除或换库后不得复建旧记录。
    Connection c;
    auto url = QUrl::fromLocalFile(QFileInfo(file).absoluteFilePath());
    url.setQuery("mode=rw");
    c.db.setDatabaseName(url.toString(QUrl::FullyEncoded));
    c.db.setConnectOptions("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=0");
    if (!c.db.open()) return;
    QSqlQuery q(c.db);
    if (!q.exec("PRAGMA foreign_keys=ON") || !q.exec("BEGIN IMMEDIATE")) return;
    if (q.exec("PRAGMA user_version") && q.next() && q.value(0).toInt() == 2) {
        q.finish();
        if (insertCompact(c.db, rows).isEmpty() && c.db.commit()) return;
    }
    c.db.rollback();
}

bool hydrate(const QString &file, Entries &items, QString &error, bool images, QSet<QString> *unreadable,
             CompactRows *missing)
{
    error.clear();
    if (unreadable) unreadable->clear();
    if (missing) missing->clear();
    const auto pending = [images](const Entry &e) {
        return !e.deferredKind.isEmpty() && (images || e.deferredKind != "image");
    };
    if (std::none_of(items.cbegin(), items.cend(), pending)) return true;
    Connection c;
    if (!c.open(file, error, true)) return false;
    QSqlQuery q(c.db);
    const bool compact = std::any_of(items.cbegin(), items.cend(), [](const Entry &e) {
        return e.deferredKind == "text" && e.bytes >= compactThreshold;
    }) && c.db.tables().contains("compact_text")
       && q.prepare("SELECT c.payload,t.payload FROM contents c LEFT JOIN compact_text t USING(id) WHERE c.id=?");
    if (!compact && !q.prepare("SELECT payload FROM contents WHERE id=?")) {
        error = sqlError(q);
        return false;
    }
    for (auto &e : items) {
        if (!pending(e)) continue;
        q.bindValue(0, e.id);
        if (!q.exec()) {
            error = sqlError(q);
            return false;
        }
        auto copy = e;
        const bool found = q.next();
        if (!found && q.lastError().isValid()) {
            error = sqlError(q);
            return false;
        }
        QString issue;
        if (found && decode(q.value(0).toByteArray(), copy, issue,
                            compact ? q.value(1).toByteArray() : QByteArray{}, missing)) {
            e = std::move(copy);
        } else if (unreadable) {
            unreadable->insert(e.id);
        } else {
            error = issue.isEmpty() ? invalid() : issue;
            return false;
        }
        q.finish();
    }
    return true;
}

bool load(const QString &file, Entries &items, QByteArray &revision, QString &error)
{
    error.clear();
    items.clear();
    revision.clear();
    if (!QSqlDatabase::isDriverAvailable("QSQLITE")) {
        error = tr("缺少 SQLite 驱动，请完整解压应用。");
        return false;
    }
    QByteArray source;
    if (QFile::exists(file)) {
        Connection c;
        if (!c.open(file, error)) return false;
        if (!c.db.transaction()) {
            error = c.db.lastError().text();
            return false;
        }
        int version = 0;
        error = schema(c.db, revision, source, version);
        if (!error.isEmpty()) return false;
        if (version == 1) {
            if (!readRows(c.db, &items, error)) return false;
            QSqlQuery q(c.db);
            if (!q.exec("ALTER TABLE state ADD COLUMN catalog BLOB") || !q.exec("PRAGMA user_version=2")) {
                error = sqlError(q);
                return false;
            }
            error = writeCatalog(c.db, items, revision);
            if (!error.isEmpty()) return false;
        } else if (version == 2) {
            error = readCatalog(c.db, items, revision);
            if (!error.isEmpty()) return false;
        }
        if (!c.db.commit()) {
            error = c.db.lastError().text();
            return false;
        }
    }

    const auto legacy = QFileInfo(file).dir().filePath("history.dat");
    if (!QFile::exists(legacy)) return true;
    auto bytes = ConfigManager::read(legacy, error);
    if (!error.isEmpty()) return false;
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    if (revision.isEmpty()) {
        auto doc = QJsonDocument::fromJson(Desktop::protect(bytes, true, error));
        bytes.clear();
        if (!doc.isArray()) {
            if (error.isEmpty()) error = invalid();
            return false;
        }
        for (const auto &value : doc.array()) {
            auto entry = Entry::read(value.toObject(), true);
            if (!entry.hasData() || entry.image != value.toObject().value("image").toString()) {
                error = invalid();
                return false;
            }
            entry.indexHistory();
            items.append(std::move(entry));
        }
        doc = {};
        const auto result = persist(file, items, {}, digest);
        if (!result.error.isEmpty()) {
            error = result.error;
            return false;
        }
        revision = result.digest;
        source = digest;
    }
    // 只清理已经逐条核对并提交的旧文件。中断后按密文摘要继续，不覆盖其它版本生成的历史。
    QFile original(legacy);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (source != digest || !original.open(QIODevice::ReadOnly) || !hash.addData(&original)
        || hash.result() != digest || !original.remove()) {
        error = tr("旧复制记录与数据库并存，已暂停写入。请备份并移出 history.dat 后重启。");
        return false;
    }
    return true;
}

SnapshotWriter::Result save(const QString &file, const Entries &items, const QByteArray &revision)
{
#ifdef Q_OS_WIN
    return persist(file, items, revision);
#else
    Q_UNUSED(file)
    Q_UNUSED(items)
    Q_UNUSED(revision)
    return {};
#endif
}

} // namespace jy::HistoryRepository
