#include "services/snapshotwriter.h"

#include <QtConcurrent/QtConcurrentRun>

namespace jy {

SnapshotWriter::SnapshotWriter(const Entries &items, QString file, Save save)
    : m_items(items), m_file(std::move(file)), m_save(save)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(80);
    connect(&m_delay, &QTimer::timeout, this, &SnapshotWriter::dispatch);
    connect(&m_watcher, &QFutureWatcher<Result>::finished, this, [this] {
        if (!m_running || !m_watcher.isFinished()) return;
        const auto error = collect();
        if (!error.isEmpty()) emit failed(error);
        else if (m_dirty && !m_delay.isActive()) dispatch();
        else if (!m_dirty) emit settled();
    });
}

SnapshotWriter::~SnapshotWriter()
{
    QString error;
    if (!flush(error)) qWarning().noquote() << error;
}

void SnapshotWriter::reset(const QString &file, const QByteArray &digest)
{
    Q_ASSERT(!m_running && !m_dirty);
    m_file = file;
    m_digest = digest;
}

void SnapshotWriter::schedule()
{
    m_dirty = true;
    // 以首条变更为计时起点，持续复制也能定期保存。
    if (!m_delay.isActive()) m_delay.start();
}

void SnapshotWriter::dispatch()
{
    if (m_running || !m_dirty) return;
    m_dirty = false;
    m_running = true;
    m_watcher.setFuture(QtConcurrent::run(m_save, m_file, m_items, m_digest));
}

QString SnapshotWriter::collect()
{
    if (!m_running) return {};
    m_watcher.waitForFinished();
    const auto result = m_watcher.result();
    m_running = false;
    if (result.error.isEmpty()) m_digest = result.digest;
    else m_dirty = true;
    return result.error;
}

bool SnapshotWriter::commit(const Entries &next, QString &error)
{
    // 删除、清空、编辑等操作同步确认。等待旧写入，避免过期快照覆盖用户操作。
    m_delay.stop();
    collect();
    const auto result = m_save(m_file, next, m_digest);
    error = result.error;
    if (!error.isEmpty()) return false;
    m_digest = result.digest;
    m_dirty = false;
    return true;
}

bool SnapshotWriter::flush(QString &error)
{
    error.clear();
    collect();
    return !m_dirty || commit(m_items, error);
}

} // namespace jy
