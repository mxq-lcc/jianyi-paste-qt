#include "utils/template.h"

#include <QRegularExpression>

namespace jy::Template {

// 字段允许中英文、数字、空格及常用标点，跳过 JSON 属性和多行代码。
static const QRegularExpression token(QStringLiteral(R"([{｛]([\p{L}\p{N}_ .·（）()/-]{1,80})[}｝])"));
static const QStringList builtin{"日期", "时间", "日期时间", "剪贴板"};

// 收集字段和替换字段必须使用相同的判断，避免同名字段误改代码。
static QString fieldName(const QString &source, const QRegularExpressionMatch &match)
{
    const auto key = match.captured(1).trimmed();
    if (key.isEmpty() || match.capturedView().front() == u'｛') return key;
    static const QRegularExpression statement(QStringLiteral(
        R"(^(?:return|throw|yield|break|continue|pass|raise|import|export|await|var|let|const)(?:\s|$))"));
    if (statement.match(key).hasMatch()) return {};
    static const QRegularExpression block(QStringLiteral(
        R"((?:=>|\b(?:else|try|finally|do|loop)|\b(?:class|struct|namespace|enum)\s+[\w.]+|(?:\b(?:if|switch|for|while|catch|function)\s*|[\w.]+)\([^{};]*\))\s*$)"));
    const auto end = match.capturedStart();
    const auto start = qMax<qsizetype>(0, end - 256);
    if (block.matchView(QStringView(source).mid(start, end - start)).hasMatch()) return {};
    return key;
}

QStringList fields(const QString &source)
{
    QStringList keys;
    for (const auto &match : token.globalMatch(source)) {
        const QString key = fieldName(source, match);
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
        const auto key = fieldName(source, match);
        if (key.isEmpty()) continue;
        expanded += QStringView(source).mid(start, match.capturedStart() - start);
        expanded += all.value(key, match.captured());
        start = match.capturedEnd();
    }
    expanded += QStringView(source).mid(start);
    return expanded;
}

} // namespace jy::Template
