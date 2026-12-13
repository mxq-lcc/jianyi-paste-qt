#pragma once

#include <QJsonObject>
#include <QStringList>

namespace jy {

// 两个库在显示和复制时共用条目，持久化时保持各自的 JSON 字段名。
struct Entry {
    QString id, name, category, content, image;
    QStringList files;
    QString created, updated;
    int count = 0;
    int order = -1;
    bool pinned = false;

    QString kind() const;
    QString preview() const;
    bool hasData() const;
    QJsonObject json(bool history = false) const;
    static Entry read(const QJsonObject &obj, bool history = false);
    static QString newId();
    static QString timestamp();
    static QString normalizeCategory(const QString &value);
};

using Entries = QList<Entry>;

} // namespace jy
