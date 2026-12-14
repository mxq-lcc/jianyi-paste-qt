#pragma once

#include "core/entry.h"
#include <QFutureWatcher>
#include <QTimer>

namespace jy {

// 每个文件最多一个在途快照。UI 线程保有最新数据，后台只接收按值复制的快照。
class SnapshotWriter final : public QObject {
    Q_OBJECT
public:
    struct Result {
        QString error;
        QByteArray digest;
    };
    using Save = Result (*)(const QString &, const Entries &, const QByteArray &);
    SnapshotWriter(const Entries &items, QString file, Save save);
    ~SnapshotWriter() override;
    QString file() const { return m_file; }
    void reset(const QString &file, const QByteArray &digest);
    void schedule();
    bool commit(const Entries &next, QString &error);
    bool flush(QString &error);

signals:
    void failed(const QString &error);
    void settled();

private:
    void dispatch();
    QString collect();
    // 所属服务的条目容器先于 writer 构造，晚于 writer 析构。
    const Entries &m_items;
    QString m_file;
    Save m_save;
    QByteArray m_digest;
    QTimer m_delay;
    QFutureWatcher<Result> m_watcher;
    bool m_running = false, m_dirty = false;
};

} // namespace jy
