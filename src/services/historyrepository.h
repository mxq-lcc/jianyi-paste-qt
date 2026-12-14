#pragma once

#include "services/snapshotwriter.h"
#include <QHash>
#include <QSet>

namespace jy::HistoryRepository {

// 复制记录的内容在 ID 生命周期内保持不变，重复收录只更新顺序、时间和次数。
bool load(const QString &file, Entries &items, QByteArray &revision, QString &error);
inline constexpr int compactThreshold = 64 * 1024;
// 先试压一小段，避免为高熵内容反复压缩整条记录。
bool compressible(const QString &text);
using CompactRows = QHash<QString, QByteArray>;
// 仅列表和搜索可跳过单条损坏。打开数据库与 SQL 错误始终中止读取。
bool hydrate(const QString &file, Entries &items, QString &error, bool images = false,
             QSet<QString> *unreadable = nullptr, CompactRows *missing = nullptr);
// 搜索旧记录时仅补写加密缓存。只读或繁忙时放弃，不影响查询结果。
void cacheCompact(const QString &file, const CompactRows &rows);
SnapshotWriter::Result save(const QString &file, const Entries &items, const QByteArray &revision);

} // namespace jy::HistoryRepository
