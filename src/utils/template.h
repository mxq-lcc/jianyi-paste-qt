#pragma once

#include <QDateTime>
#include <QHash>
#include <QStringList>

namespace jy::Template {
QStringList fields(const QString &source);
QString expand(const QString &source, const QHash<QString, QString> &values,
               const QString &clipboard, const QDateTime &now = QDateTime::currentDateTime());
} // namespace jy::Template
