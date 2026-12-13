#include "utils/template.h"

#include <QRegularExpression>

namespace jy::Template {

static const QRegularExpression token(QStringLiteral(R"([{｛]([^{}｛｝]+)[}｝])"));
static const QStringList builtin{"日期", "时间", "日期时间", "剪贴板"};

QStringList fields(const QString &source)
{
    QStringList keys;
    for (const auto &match : token.globalMatch(source)) {
        const QString key = match.captured(1).trimmed();
        if (!key.isEmpty() && !builtin.contains(key) && !keys.contains(key)) keys << key;
    }
    return keys;
}

QString expand(const QString &source, const QHash<QString, QString> &values,
               const QString &clipboard, const QDateTime &now)
{
    auto all = values;
    all.insert("日期", now.toString("yyyy-MM-dd"));
    all.insert("时间", now.toString("HH:mm"));
    all.insert("日期时间", now.toString("yyyy-MM-dd HH:mm"));
    all.insert("剪贴板", clipboard);

    // 单次扫描，用户填写的内容和剪贴板内的花括号不再展开。
    QString expanded;
    qsizetype start = 0;
    for (const auto &match : token.globalMatch(source)) {
        expanded += QStringView(source).mid(start, match.capturedStart() - start);
        expanded += all.value(match.captured(1).trimmed(), match.captured());
        start = match.capturedEnd();
    }
    expanded += QStringView(source).mid(start);
    return expanded;
}

} // namespace jy::Template
