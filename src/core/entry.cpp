#include "core/entry.h"

#include <QDateTime>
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
    return !image.isEmpty() ? "image" : !files.isEmpty() ? "files" : "text";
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
        e.name = obj["name"].toString().trimmed();
        if (e.name.isEmpty()) e.name = e.content.simplified().left(24);
        if (e.name.isEmpty()) e.name = QStringLiteral("图片");
        e.category = normalizeCategory(obj["category"].toString());
    }
    return e;
}

} // namespace jy
