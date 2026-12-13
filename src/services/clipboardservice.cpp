#include "services/clipboardservice.h"
#include "core/configmanager.h"
#include "platform/desktop.h"

#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>
#include <QUrl>

namespace jy {

static const QString orbitFormat = QStringLiteral("application/x-jianyi-orbit");

static SnapshotWriter::Result writeHistory(const QString &file, const Entries &items, const QByteArray &)
{
#ifdef Q_OS_WIN
    QJsonArray list;
    for (const auto &e : items) list.append(e.json(true));
    QString error;
    const auto bytes = Desktop::protect(QJsonDocument(list).toJson(QJsonDocument::Compact), false, error);
    if (error.isEmpty()) ConfigManager::write(file, bytes, error);
    return {error, {}};
#else
    Q_UNUSED(file)
    Q_UNUSED(items)
    return {};
#endif
}

ClipboardService::ClipboardService(ConfigManager *config, QObject *parent)
    : QObject(parent), m_config(config), m_writer(m_items, config->path("history.dat"), writeHistory)
{
    connect(&m_writer, &SnapshotWriter::failed, this, &ClipboardService::failed);
}

bool ClipboardService::load(QString &error)
{
    if (!flush(error)) return false;
    const auto file = m_writer.file();
    if (!QFile::exists(file)) {
#ifdef Q_OS_WIN
        m_items.clear();
        m_blocked = false;
        emit changed();
#endif
        return true;
    }
    m_blocked = true;
    const auto bytes = ConfigManager::read(file, error);
    if (!error.isEmpty()) return false;
    const auto doc = QJsonDocument::fromJson(Desktop::protect(bytes, true, error));
    if (!doc.isArray()) {
        if (error.isEmpty()) error = tr("无法读取复制记录，已暂停写入。");
        return false;
    }
    const auto array = doc.array();
    Entries next;
    next.reserve(array.size());
    for (const auto &value : array) {
        auto item = Entry::read(value.toObject(), true);
        if (!item.hasData()) {
            error = tr("无法读取复制记录，已暂停写入。");
            return false;
        }
        next.append(std::move(item));
    }
    m_items = std::move(next);
    m_blocked = false;
    emit changed();
    return true;
}

bool ClipboardService::commit(Entries next, QString &error)
{
    if (m_blocked) {
        error = tr("记录文件未能解密，请先检查数据目录。");
        return false;
    }
    if (!m_writer.commit(next, error)) return false;
    m_items = std::move(next);
    emit changed();
    return true;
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
        e.content = data->text().left(100000);
        if (!e.content.isEmpty() && e.content.back().isHighSurrogate()) e.content.chop(1);
    }
    return e;
}

Entries ClipboardService::append(Entries items, Entry entry, const QJsonObject &prefs)
{
    if (!entry.hasData()) return items;
    entry.id = Entry::newId();
    entry.created = entry.updated = Entry::timestamp();
    entry.count = 1;
    for (int i = 0; i < items.size(); ++i) {
        const auto &old = items.at(i);
        if (old.image != entry.image || old.content != entry.content
            || old.files != entry.files) continue;
        entry.id = old.id;
        entry.created = old.created;
        entry.count = qMin(old.count, INT_MAX - 1) + 1;
        entry.pinned = old.pinned;
        items.removeAt(i);
        break;
    }
    items.prepend(entry);
    int texts = qBound(10, prefs["textMax"].toInt(500), 2000);
    int images = qBound(1, prefs["imageMax"].toInt(30), 200);
    int files = qBound(1, prefs["filesMax"].toInt(100), 500);
    items.removeIf([&](const Entry &e) {
        int &remaining = !e.image.isEmpty() ? images : !e.files.isEmpty() ? files : texts;
        return --remaining < 0 && !e.pinned;
    });
    return items;
}

void ClipboardService::start()
{
    if (m_listening) return;
    m_listening = true;
    m_lastSeen = Desktop::clipboardSequence();
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (m_blocked) return;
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

bool ClipboardService::put(const Entry &entry, QString &error)
{
    error.clear();
    m_sequence = 0;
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
