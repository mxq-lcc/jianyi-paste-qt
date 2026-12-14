#include "core/entry.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QUuid>

namespace jy {

QString Entry::newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString Entry::timestamp()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString Entry::normalizeCategory(const QString &value)
{
    const QString trimmed = value.trimmed();
    return trimmed.isEmpty() || trimmed == "全部" ? QStringLiteral("常用") : trimmed;
}

QString Entry::kind() const
{
    if (!deferredKind.isEmpty()) return deferredKind;
    return !image.isEmpty() ? "image" : !files.isEmpty() ? "files" : "text";
}

void Entry::indexHistory()
{
    if (!fingerprint.isEmpty()) return;
    QByteArray source;
    QDataStream stream(&source, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_5);
    stream << content << files;
    bytes = content.size() * 2;
    for (const auto &file : files) bytes += file.size() * 2;
    if (!image.isEmpty()) {
        const auto encoded = QStringView(image).sliced(image.indexOf(',') + 1);
        bytes += encoded.size() / 4 * 3 - (encoded.endsWith(u"==") ? 2 : encoded.endsWith(u'=') ? 1 : 0);
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(source);
    if (!image.isEmpty()) hash.addData(QByteArrayView(reinterpret_cast<const char *>(image.utf16()), image.size() * 2));
    fingerprint = hash.result();
}

void Entry::releasePayload()
{
    if (!deferredKind.isEmpty()) return;
    deferredKind = kind();
    content.clear();
    files.clear();
    image.clear();
}

bool Entry::hasData() const
{
    return !content.trimmed().isEmpty() || !image.isEmpty() || !files.isEmpty();
}

QString Entry::preview() const
{
    if (!files.isEmpty()) return files.join('\n');
    return content;
}

QJsonObject Entry::json(bool history) const
{
    QJsonObject obj{{"id", id}, {"image", image.isEmpty() ? QJsonValue() : QJsonValue(image)}};
    if (history) {
        obj["text"] = content;
        obj["files"] = QJsonArray::fromStringList(files);
        obj["kind"] = kind();
        obj["createdAt"] = created;
        obj["lastAt"] = updated;
        obj["count"] = count;
        obj["pinned"] = pinned;
    } else {
        obj["name"] = name;
        obj["category"] = category;
        obj["content"] = content;
        obj["updatedAt"] = updated;
        obj["copyCount"] = count;
        if (literal) obj["literal"] = true;
        obj["order"] = order < 0 ? QJsonValue() : QJsonValue(order);
    }
    return obj;
}

Entry Entry::read(const QJsonObject &obj, bool history)
{
    Entry e;
    e.id = obj["id"].toString();
    if (e.id.isEmpty()) e.id = newId();
    e.updated = obj[history ? "lastAt" : "updatedAt"].toString();
    if (e.updated.isEmpty()) e.updated = timestamp();
    e.created = obj["createdAt"].toString(e.updated);
    e.content = obj[history ? "text" : "content"].toString();
    e.image = obj["image"].toString();
    if (!e.image.startsWith("data:image/")) e.image.clear();
    e.count = qMax(history ? 1 : 0, obj[history ? "count" : "copyCount"].toInt());
    if (history) {
        e.pinned = obj["pinned"].toBool();
        for (const auto &item : obj["files"].toArray())
            if (!item.toString().isEmpty()) e.files << item.toString();
    } else {
        e.order = qMax(-1, obj["order"].toInt(-1));
        e.literal = obj["literal"].toBool();
        e.name = obj["name"].toString().trimmed();
        if (e.name.isEmpty()) e.name = e.content.simplified().left(24);
        if (e.name.isEmpty()) e.name = QStringLiteral("图片");
        e.category = normalizeCategory(obj["category"].toString());
    }
    return e;
}

} // namespace jy
