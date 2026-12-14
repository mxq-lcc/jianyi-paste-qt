#include "services/libraryservice.h"
#include "core/configmanager.h"
#include "services/clipboardservice.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <algorithm>

namespace jy {

static SnapshotWriter::Result writeLibrary(const QString &file, const Entries &items, const QByteArray &digest)
{
    QString error;
    const auto data = LibraryService::serialize(items);
    if (!digest.isEmpty()) {
        const auto current = ConfigManager::read(file, error);
        if (!error.isEmpty()) return {error, {}};
        if (QCryptographicHash::hash(current, QCryptographicHash::Sha256) != digest)
            return {LibraryService::tr("词库已被其他程序修改。请重启后核对最新内容，再重新操作。"), {}};
    }
    if (!ConfigManager::write(file, data, error)) return {error, {}};
    return {{}, QCryptographicHash::hash(data, QCryptographicHash::Sha256)};
}

LibraryService::LibraryService(const QString &file, QObject *parent)
    : QObject(parent), m_writer(m_items, file, writeLibrary)
{
    connect(&m_writer, &SnapshotWriter::failed, this, &LibraryService::failed);
}

static bool validImage(const QString &image)
{
    return image.isEmpty() || (image.startsWith("data:image/") && !ClipboardService::decode(image).isNull());
}

Entries LibraryService::parse(const QByteArray &json, QString &error, bool validateImages,
                              bool *isBackup, QList<int> *skippedImages)
{
    error.clear();
    if (skippedImages) skippedImages->clear();
    const auto doc = QJsonDocument::fromJson(json);
    if (isBackup) *isBackup = doc.object().value("app") == "jianyi-orbit-paste"
        && doc.object().value("version").toInt() == 1 && doc.object().value("snippets").isArray();
    const auto array = doc.isArray() ? QJsonValue(doc.array()) : doc.object().value("snippets");
    if (!array.isArray()) {
        error = tr("需要词条数组或含 snippets 数组的 JSON 文件。");
        return {};
    }
    Entries result;
    QSet<QString> ids;
    const auto values = array.toArray();
    if (isBackup && values.size() > (*isBackup ? maxBackupItems : 5000)) {
        error = *isBackup ? tr("备份上限为 10 万条、256 MiB。") : tr("一次最多导入 5000 条，请拆分文件。");
        return {};
    }
    result.reserve(values.size());
    ids.reserve(values.size());
    int row = 0;
    for (const auto &value : values) {
        ++row;
        Entry e = Entry::read(value.toObject());
        if (validateImages && !validImage(value.toObject().value("image").toString())) {
            if (skippedImages) {
                skippedImages->append(row);
                continue;
            }
            error = tr("第 %1 条图片无法解码，已取消导入。").arg(row);
            return {};
        }
        if (!e.hasData()) {
            error = tr("第 %1 条缺少正文或图片，已取消读取。").arg(row);
            return {};
        }
        if (ids.contains(e.id)) e.id = Entry::newId();
        ids << e.id;
        result << e;
    }
    return result;
}

QByteArray LibraryService::serialize(const Entries &items, bool backup)
{
    QJsonArray array;
    for (const auto &item : items) array.append(item.json());
    if (!backup) return QJsonDocument(array).toJson(QJsonDocument::Compact);
    return QJsonDocument(QJsonObject{{"app", "jianyi-orbit-paste"}, {"version", 1},
                                    {"exportedAt", Entry::timestamp()}, {"snippets", array}}).toJson();
}

bool LibraryService::writeBackup(const Entries &items, const QString &path, QString &error)
{
    // 手动导出与替换前备份共用预检，任何失败都不能覆盖已有文件。
    for (qsizetype i = 0; i < items.size(); ++i) {
        const auto &entry = items.at(i);
        if (!validImage(entry.image)) {
            error = tr("词库第 %1 条「%2」的图片损坏。请更换或移除图片后重试，未写入备份或替换词库。")
                .arg(i + 1).arg(entry.name.left(48));
            return false;
        }
        if (entry.image.isEmpty() && entry.content.trimmed().isEmpty()) {
            error = tr("第 %1 条缺少正文或图片，已取消读取。").arg(i + 1);
            return false;
        }
    }
    if (items.size() <= maxBackupItems) {
        const auto bytes = serialize(items, true);
        if (bytes.size() <= maxBackupBytes) return ConfigManager::write(path, bytes, error);
    }
    error = tr("备份上限为 10 万条、256 MiB。");
    return false;
}

Entries LibraryService::presets(QString &error)
{
    const auto bytes = ConfigManager::read(":/presets.json", error);
    return error.isEmpty() ? parse(bytes, error) : Entries{};
}

bool LibraryService::load(QString &error)
{
    if (!flush(error)) return false;
    if (!QFile::exists(file())) {
        auto initial = presets(error);
        return error.isEmpty() && commit(initial, error);
    }
    return read(file(), error);
}

bool LibraryService::read(const QString &file, QString &error)
{
    const auto bytes = ConfigManager::read(file, error);
    if (!error.isEmpty()) return false;
    Entries next = parse(bytes, error);
    if (!error.isEmpty()) return false;
    m_writer.reset(file, QCryptographicHash::hash(bytes, QCryptographicHash::Sha256));
    m_items = std::move(next);
    emit changed();
    return true;
}

bool LibraryService::open(const QString &file, bool copyIfMissing, QString &error)
{
    if (!flush(error)) return false;
    if (!QFile::exists(file)) {
        if (!copyIfMissing) {
            error = tr("找不到已选词库 %1，请检查目录或同步盘。").arg(file);
            return false;
        }
        if (!ConfigManager::write(file, serialize(m_items), error)) return false;
    }
    return read(file, error);
}

bool LibraryService::commit(Entries next, QString &error)
{
    if (!m_writer.commit(next, error)) return false;
    m_items = std::move(next);
    emit changed();
    return true;
}

bool LibraryService::save(Entry entry, QString &error)
{
    entry.name = entry.name.trimmed();
    if (!entry.hasData() || entry.name.isEmpty()) {
        error = tr("请填写名称，并输入正文或选择图片。");
        return false;
    }
    entry.category = Entry::normalizeCategory(entry.category);
    entry.updated = Entry::timestamp();
    if (entry.id.isEmpty()) entry.id = Entry::newId();
    entry.order = 0;
    Entries next{entry};
    for (Entry other : std::as_const(m_items)) {
        if (other.id == entry.id) {
            next.first().count = other.count;
            continue;
        }
        if (other.order >= 0) other.order = qMin(other.order, INT_MAX - 1) + 1;
        next << other;
    }
    return commit(next, error);
}

bool LibraryService::remove(const QString &id, QString &error)
{
    Entries next = m_items;
    next.removeIf([&](const Entry &e) { return e.id == id; });
    return commit(next, error);
}

bool LibraryService::increment(const QString &id, QString &error)
{
    error.clear();
    for (auto &e : m_items) {
        if (e.id != id) continue;
        if (e.count == INT_MAX) return true;
        ++e.count;
        m_writer.schedule();
        emit countChanged(e.id, e.count);
        return true;
    }
    error = tr("词条已不存在。");
    return false;
}

bool LibraryService::move(const QString &from, const QString &to, QString &error)
{
    Entries next = filter(m_items, {}, {});
    const auto index = [&](const QString &id) {
        return std::find_if(next.cbegin(), next.cend(), [&](const Entry &e) { return e.id == id; }) - next.cbegin();
    };
    const auto a = index(from), b = index(to);
    if (a == b || a == next.size() || b == next.size()) return true;
    next.move(a, b);
    for (int i = 0; i < next.size(); ++i) next[i].order = i;
    return commit(next, error);
}

bool LibraryService::restore(const Entries &entries, QString &backup, QString &error)
{
    backup.clear();
    if (!flush(error)) return false;
    const auto name = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") + "-before-restore.json";
    const auto path = QFileInfo(file()).dir().filePath(name);
    if (QFile::exists(path)) {
        error = tr("备份文件已存在，请稍后重试。");
        return false;
    }
    if (!writeBackup(m_items, path, error)) return false;
    backup = path;
    return commit(entries, error);
}

int LibraryService::merge(const Entries &incoming, QString &error)
{
    const auto key = [](const Entry &e) {
        return QStringList{e.name, e.category, e.content, e.image, QString::number(e.literal)};
    };
    Entries next = m_items;
    QSet<QStringList> seen;
    for (const auto &e : std::as_const(m_items)) seen.insert(key(e));
    int added = 0;
    for (Entry e : incoming) {
        const auto identity = key(e);
        if (seen.contains(identity)) continue;
        seen.insert(identity);
        e.id = Entry::newId();
        next << e;
        ++added;
    }
    if (added && !commit(next, error)) return -1;
    return added;
}

QStringList LibraryService::categories(const Entries &items, const QStringList &preferred)
{
    QSet<QString> remaining;
    QStringList groups, result;
    for (const auto &e : items) {
        if (remaining.contains(e.category)) continue;
        remaining.insert(e.category);
        groups << e.category;
    }
    if (preferred.isEmpty()) return groups;
    for (const auto &group : preferred)
        if (remaining.remove(group)) result << group;
    for (const auto &group : std::as_const(groups))
        if (remaining.contains(group)) result << group;
    return result;
}

// 按 U+4E00 到 U+9FFF 的顺序存放 pinyin-pro 3.29.4 的单字首字母，授权见资源目录。
QString LibraryService::initials(const QString &text)
{
    static const QByteArray table = [] {
        QFile f(":/initials.txt");
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
    }();
    QString result;
    result.reserve(text.size());
    for (const QChar c : text) {
        const int n = c.unicode() - 0x4e00;
        if (n >= 0 && n < table.size() && c.unicode() <= 0x9fff) result += QLatin1Char(table.at(n));
        else if (!c.isSpace()) result += c.toLower();
    }
    return result;
}

Entries LibraryService::filter(const Entries &items, const QString &query, const QString &category,
                               bool frequency, bool history)
{
    const QString q = query.trimmed().toLower();
    const bool latin = !q.isEmpty() && std::all_of(q.cbegin(), q.cend(), [](QChar c) {
        return c >= 'a' && c <= 'z';
    });
    struct Match {
        const Entry *entry;
        int score;
    };
    QList<Match> matches;
    matches.reserve(items.size());
    for (const auto &e : items) {
        if (!category.isEmpty() && (history ? e.kind() : e.category) != category) continue;
        int score = 0;
        if (!q.isEmpty()) {
            const auto name = history ? e.preview() : e.name;
            if (name.startsWith(q, Qt::CaseInsensitive)) score = 100;
            else if (name.contains(q, Qt::CaseInsensitive)) score = 70;
            else if (latin) {
                const auto shortName = initials(name);
                if (shortName.startsWith(q)) score = 90;
                else if (shortName.contains(q)) score = 60;
            }
            if (!score && !history && e.content.contains(q, Qt::CaseInsensitive)) score = 40;
            if (!score) continue;
        }
        matches.append({&e, score});
    }
    const auto before = [&](const Match &left, const Match &right) {
        const auto &a = *left.entry, &b = *right.entry;
        if (!q.isEmpty())
            return left.score == right.score ? a.updated > b.updated : left.score > right.score;
        if (history) return a.pinned && !b.pinned;
        if (frequency && a.count != b.count) return a.count > b.count;
        if (a.order != b.order) return b.order < 0 || (a.order >= 0 && a.order < b.order);
        return a.order < 0 && a.count > b.count;
    };
    if (!std::is_sorted(matches.cbegin(), matches.cend(), before))
        std::stable_sort(matches.begin(), matches.end(), before);
    Entries result;
    result.reserve(matches.size());
    for (const auto &match : std::as_const(matches)) result.append(*match.entry);
    return result;
}

} // namespace jy
