#include "services/historysearch.h"
#include "services/historyrepository.h"
#include "services/libraryservice.h"

#include <QDataStream>
#include <QIODevice>
#include <QThread>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentMap>
#include <algorithm>

namespace jy {

void HistorySearch::Key::unpack()
{
    if (packed.isEmpty()) return;
    QDataStream in(qUncompress(packed));
    in >> text >> initials;
}

qsizetype HistorySearch::Key::pack()
{
    // 长文本按压缩后的开销入缓存，避免一次顺序扫描挤掉上一轮的全部命中项。
    packed.clear();
    if (HistoryRepository::compressible(text)) {
        QByteArray bytes;
        QDataStream out(&bytes, QIODevice::WriteOnly);
        out << text << initials;
        auto compressed = qCompress(bytes, 1);
        if (!compressed.isEmpty() && compressed.size() < bytes.size() / 2) {
            packed = std::move(compressed);
            text.clear();
            initials.clear();
        }
    }
    return 128 + packed.size() + (text.size() + initials.size()) * 2;
}

HistorySearch::Result HistorySearch::find(const QString &file, const Entries &items,
                                          const QString &query, const QString &kind, unsigned request,
                                          const std::function<void(qsizetype)> &progress)
{
    const auto q = query.trimmed().toLower();
    // Qt 6.5 的不区分大小写长串查找可能跳过代理对。仅此类查询显式折叠大小写。
    const bool hasPair = std::any_of(q.cbegin(), q.cend(), [](QChar c) { return c.isHighSurrogate(); });
    const auto folded = hasPair ? q.toCaseFolded() : QString{};
    const bool latin = std::all_of(q.cbegin(), q.cend(), [](QChar c) { return c >= 'a' && c <= 'z'; });
    struct Match { Entry entry; int score; };
    QList<Match> matches;
    Result result;
    QMutexLocker lock(&m_mutex);
    if (generation != request) return {};
    // 独立线程池避免与外层搜索争用同一线程池。每个分组自行打开只读连接。
    QThreadPool workers;
    workers.setMaxThreadCount(qBound(1, QThread::idealThreadCount() / 2, 8));
    constexpr qsizetype batchSize = 64;
    for (qsizetype offset = 0; offset < items.size(); offset += batchSize) {
        if (generation != request) return {};
        Entries batch;
        Entries originals;
        QHash<QString, Key> cached;
        qint64 pendingBytes = 0;
        for (const auto &entry : items.mid(offset, batchSize)) {
            if ((!kind.isEmpty() && kind != entry.kind()) || entry.kind() == "image") continue;
            originals << entry;
            if (const auto *key = m_keys.object(entry.id)) cached.insert(entry.id, *key);
            else {
                batch << entry;
                if (!entry.deferredKind.isEmpty()) pendingBytes += entry.bytes;
            }
        }
        QString error;
        QSet<QString> unreadable;
        HistoryRepository::CompactRows missing;
        if (pendingBytes >= 1024 * 1024 && workers.maxThreadCount() > 1) {
            struct Part {
                Entries rows;
                QSet<QString> bad;
                QString error;
                HistoryRepository::CompactRows missing;
            };
            QList<Part> parts;
            const qsizetype chunk = qMax<qsizetype>(1, (batch.size() + 7) / 8);
            for (qsizetype i = 0; i < batch.size(); i += chunk)
                parts.append({batch.mid(i, chunk), {}, {}, {}});
            QtConcurrent::blockingMap(&workers, parts, [&](Part &part) {
                if (generation == request)
                    HistoryRepository::hydrate(file, part.rows, part.error, false, &part.bad, &part.missing);
            });
            if (generation != request) return {};
            batch.clear();
            // 保持与原记录的对应关系和同分排序，损坏的记录仍占一个位置。
            for (const auto &part : std::as_const(parts)) {
                if (!part.error.isEmpty()) return {{}, part.error};
                unreadable.unite(part.bad);
                missing.insert(part.missing);
                batch += part.rows;
            }
        } else if (!HistoryRepository::hydrate(file, batch, error, false, &unreadable,
                                               pendingBytes >= 512 * 1024 ? &missing : nullptr)) {
            return {{}, error};
        }
        if (generation != request) return {};
        HistoryRepository::cacheCompact(file, missing);
        result.skipped += unreadable.size();
        qsizetype unread = 0;
        for (const auto &entry : std::as_const(originals)) {
            if (generation != request) return {};
            bool changed = !cached.contains(entry.id);
            if (unreadable.contains(entry.id)) {
                ++unread;
                continue;
            }
            Key key = changed ? Key{batch.at(unread++).preview(), {}, {}} : cached.value(entry.id);
            key.unpack();
            const auto pos = hasPair ? key.text.toCaseFolded().indexOf(folded)
                                     : key.text.indexOf(q, 0, Qt::CaseInsensitive);
            int score = pos == 0 ? 100 : pos > 0 ? 70 : 0;
            if (!score && latin) {
                if (key.initials.isEmpty()) {
                    key.initials = LibraryService::initials(key.text);
                    changed = true;
                }
                const auto start = key.initials.indexOf(q);
                score = start == 0 ? 90 : start > 0 ? 60 : 0;
            }
            if (changed) {
                const auto cost = key.pack();
                m_keys.insert(entry.id, new Key(std::move(key)), cost);
            }
            if (score) matches.append({entry, score});
        }
        if (progress) progress(qMin(offset + batchSize, items.size()));
    }
    if (generation != request) return {};
    std::stable_sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) {
        return a.score == b.score ? a.entry.updated > b.entry.updated : a.score > b.score;
    });
    for (const auto &match : std::as_const(matches)) result.items << match.entry;
    return result;
}

} // namespace jy
