#pragma once

#include "core/entry.h"
#include <QCache>
#include <QMutex>
#include <atomic>
#include <functional>

namespace jy {

// 每个历史窗口独立缓存。只在内存中存放可搜索的内容，不将明文写入数据库。
class HistorySearch {
public:
    struct Result { Entries items; QString error; qsizetype skipped = 0; };
    std::atomic_uint generation = 0;
    Result find(const QString &file, const Entries &items, const QString &query,
                const QString &kind, unsigned request,
                const std::function<void(qsizetype)> &progress = {});

private:
    struct Key {
        QString text, initials;
        QByteArray packed;
        void unpack();
        qsizetype pack();
    };
    QMutex m_mutex;
    QCache<QString, Key> m_keys{24 * 1024 * 1024};
};

} // namespace jy
