#include "services/clipboardservice.h"
#include "services/historyrepository.h"
#include "core/configmanager.h"
#include "platform/desktop.h"

#include <QBuffer>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>

namespace jy {

static const QString orbitFormat = QStringLiteral("application/x-jianyi-orbit");

ClipboardService::ClipboardService(ConfigManager *config, QObject *parent)
    : QObject(parent), m_config(config), m_writer(m_items, config->path("history.db"), HistoryRepository::save)
{
    connect(&m_writer, &SnapshotWriter::failed, this, &ClipboardService::failed);
    connect(&m_writer, &SnapshotWriter::settled, this, [this] {
        releaseSaved();
        emit saved();
    });
    m_pause.setSingleShot(true);
    connect(&m_pause, &QTimer::timeout, this, [this] { pause(0); });
    m_expiry.setInterval(30 * 60 * 1000);
    connect(&m_expiry, &QTimer::timeout, this, [this] {
        if (m_blocked || m_config->get("historyDays").toInt() <= 0) return;
        QString error;
        if (!cleanup(error)) emit failed(error);
    });
}

bool ClipboardService::load(QString &error)
{
    if (!flush(error)) return false;
#ifdef Q_OS_WIN
    Entries next;
    QByteArray revision;
    m_blocked = true;
    if (!HistoryRepository::load(m_writer.file(), next, revision, error)) return false;
    m_writer.reset(m_writer.file(), revision);
    m_items = std::move(next);
    releaseSaved();
#endif
    m_blocked = false;
    if ((m_config->get("historyDays").toInt() > 0 || m_config->get("historyMiB").toInt() > 0)
        && !cleanup(error)) return false;
    emit changed();
    return true;
}

bool ClipboardService::commit(Entries next, QString &error)
{
    if (m_blocked) {
        error = tr("复制记录不可用，请先检查数据目录。");
        return false;
    }
    if (!m_writer.commit(next, error)) return false;
    m_items = std::move(next);
    releaseSaved();
    emit changed();
    return true;
}

void ClipboardService::releaseSaved()
{
#ifdef Q_OS_WIN
    for (auto &e : m_items) e.releasePayload();
#endif
}

bool ClipboardService::resolve(Entry &entry, QString &error) const
{
    if (entry.deferredKind.isEmpty()) return true;
    Entries batch{entry};
    if (!HistoryRepository::hydrate(database(), batch, error, true)) return false;
    entry = batch.first();
    return true;
}

qint64 ClipboardService::usage() const
{
    qint64 bytes = 0;
    for (const auto &e : m_items) bytes += e.bytes;
    return bytes;
}

bool ClipboardService::cleanup(QString &error)
{
    const auto next = retained(m_items, m_config->settings());
    return next.size() == m_items.size() || commit(next, error);
}

void ClipboardService::pause(int minutes)
{
    if (minutes > 0) m_pause.start(qMin(minutes, 1440) * 60000);
    else {
        m_pause.stop();
        m_lastSeen = Desktop::clipboardSequence();
    }
    emit pauseChanged(paused());
}

QString ClipboardService::encode(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return {};
    return "data:image/png;base64," + QString::fromLatin1(bytes.toBase64());
}

QImage ClipboardService::decode(const QString &data)
{
    const auto comma = data.indexOf(',');
    if (comma < 0) return {};
    return QImage::fromData(QByteArray::fromBase64(data.mid(comma + 1).toLatin1()));
}

Entry ClipboardService::fromMime(const QMimeData *data, const QJsonObject &prefs)
{
    Entry e;
    if (!data || data->hasFormat(orbitFormat)
        || data->hasFormat("ExcludeClipboardContentFromMonitorProcessing")
        || data->hasFormat("Clipboard Viewer Ignore")
        || data->hasFormat("application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\"")
        || data->hasFormat("application/x-qt-windows-mime;value=\"Clipboard Viewer Ignore\"")) return e;
    // Windows 的 CanIncludeInClipboardHistory 是 DWORD，零表示来源禁止加入历史。
    static const QString include = QStringLiteral("application/x-qt-windows-mime;value=\"CanIncludeInClipboardHistory\"");
    if (data->hasFormat(include) && data->data(include).left(4) == QByteArray(4, '\0')) return e;
    if (data->hasUrls()) {
        for (const auto &url : data->urls()) {
            if (url.isLocalFile()) e.files << url.toLocalFile();
        }
        if (!e.files.isEmpty()) return prefs["recordFiles"].toBool(true) ? e : Entry{};
    }
    if (data->hasImage()) {
        if (prefs["recordImage"].toBool(true)) {
            const auto image = qvariant_cast<QImage>(data->imageData());
            if (image.sizeInBytes() <= 64 * 1024 * 1024) e.image = encode(image);
        }
    } else if (data->hasText() && prefs["recordText"].toBool(true)) {
        e.content = data->text();
        if (e.content.size() > 100000) {
            e.indexHistory();
            e.truncatedFrom = e.content.size();
            e.content.truncate(100000);
        }
        if (!e.content.isEmpty() && e.content.back().isHighSurrogate()) e.content.chop(1);
        if (e.truncatedFrom) e.bytes = e.content.size() * 2;
    }
    return e;
}

Entries ClipboardService::append(Entries items, Entry entry, const QJsonObject &prefs)
{
    if (!entry.hasData()) return items;
    entry.indexHistory();
    entry.id = Entry::newId();
    entry.created = entry.updated = Entry::timestamp();
    entry.count = 1;
    for (int i = 0; i < items.size(); ++i) {
        const auto &old = items.at(i);
        if (old.fingerprint != entry.fingerprint) continue;
        entry.id = old.id;
        entry.created = old.created;
        entry.count = qMin(old.count, INT_MAX - 1) + 1;
        entry.pinned = old.pinned;
        items.removeAt(i);
        break;
    }
    items.prepend(entry);
    return retained(std::move(items), prefs);
}

Entries ClipboardService::retained(Entries items, const QJsonObject &prefs)
{
    const int days = qBound(0, prefs["historyDays"].toInt(), 3650);
    const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-days);
    const qint64 capacity = qint64(qBound(0, prefs["historyMiB"].toInt(), 102400)) * 1024 * 1024;
    qint64 remainingBytes = capacity;
    if (capacity) for (const auto &e : std::as_const(items)) if (e.pinned) remainingBytes -= e.bytes;
    int texts = qBound(10, prefs["textMax"].toInt(500), 2000);
    int images = qBound(1, prefs["imageMax"].toInt(30), 200);
    int files = qBound(1, prefs["filesMax"].toInt(100), 500);
    items.removeIf([&](const Entry &e) {
        if (e.pinned) return false;
        if (days) {
            const auto when = QDateTime::fromString(e.updated, Qt::ISODateWithMs);
            if (when.isValid() && when < cutoff) return true;
        }
        int &remaining = e.kind() == "image" ? images : e.kind() == "files" ? files : texts;
        if (remaining <= 0 || (capacity && remainingBytes < e.bytes)) return true;
        --remaining;
        remainingBytes -= e.bytes;
        return false;
    });
    return items;
}

void ClipboardService::start()
{
    if (m_listening) return;
    m_listening = true;
    m_expiry.start();
    m_lastSeen = Desktop::clipboardSequence();
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (paused()) return;
        // Windows 可能把多条延迟通知一起投递，此时只能读取同一份最新内容。
        const auto sequence = Desktop::clipboardSequence();
        if (sequence && sequence == m_lastSeen) return;
        m_lastSeen = sequence;
        const auto prefs = m_config->settings();
        if (!prefs["recordText"].toBool(true) && !prefs["recordImage"].toBool(true)
            && !prefs["recordFiles"].toBool(true)) return;
        const auto e = fromMime(QGuiApplication::clipboard()->mimeData(), prefs);
        if (!e.hasData()) return;
        m_items = append(std::move(m_items), e, prefs);
#ifdef Q_OS_WIN
        m_writer.schedule();
#endif
        emit changed();
    });
}

bool ClipboardService::put(const Entry &source, QString &error)
{
    auto entry = source;
    error.clear();
    m_sequence = 0;
    if (!resolve(entry, error)) return false;
    if (!entry.hasData()) {
        error = tr("没有可复制的内容。");
        return false;
    }
    auto data = std::make_unique<QMimeData>();
    const auto token = Entry::newId().toLatin1();
    data->setData(orbitFormat, token);
    if (!entry.image.isEmpty()) {
        const auto img = decode(entry.image);
        if (img.isNull()) {
            error = tr("图片解码失败。");
            return false;
        }
        data->setImageData(img);
    } else if (!entry.files.isEmpty()) {
        QList<QUrl> urls;
        for (const auto &path : entry.files) {
            if (!QFile::exists(path)) {
                error = tr("原文件不存在 %1").arg(path);
                return false;
            }
            urls << QUrl::fromLocalFile(path);
        }
        data->setUrls(urls);
    } else {
        data->setText(entry.content);
    }
    auto *clipboard = QGuiApplication::clipboard();
    const auto previous = Desktop::clipboardSequence();
    clipboard->setMimeData(data.release());
    const auto sequence = Desktop::clipboardSequence();
    const auto *current = sequence && sequence == previous ? nullptr : clipboard->mimeData();
    if (!current || current->data(orbitFormat) != token || Desktop::clipboardSequence() != sequence) {
        error = tr("剪贴板忙，请重试。");
        return false;
    }
    m_sequence = sequence;
    return true;
}

bool ClipboardService::remove(const QString &id, QString &error)
{
    auto next = m_items;
    next.removeIf([&](const Entry &e) { return e.id == id; });
    return commit(next, error);
}

bool ClipboardService::pin(const QString &id, QString &error)
{
    auto next = m_items;
    for (auto &e : next) if (e.id == id) e.pinned = !e.pinned;
    return commit(next, error);
}

bool ClipboardService::clear(QString &error)
{
    return commit({}, error);
}

} // namespace jy
