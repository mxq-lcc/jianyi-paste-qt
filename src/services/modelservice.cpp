#include "services/modelservice.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

namespace jy {

QUrl ModelService::endpoint(const QString &base, bool models)
{
    QUrl url(base.trimmed(), QUrl::StrictMode);
    const auto host = url.host().toLower();
    if (!url.isValid() || host.isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment())
        return {};
    const bool local = host == "localhost" || host == "127.0.0.1" || host == "::1";
    if (url.scheme() != "https" && !(url.scheme() == "http" && local)) return {};
    auto path = url.path();
    while (path.endsWith('/')) path.chop(1);
    const bool zhipu = host == "bigmodel.cn" || host.endsWith(".bigmodel.cn") || host.endsWith(".z.ai");
    const bool responses = path.endsWith("/responses") || (zhipu && path.endsWith("/api/v1"));
    for (const QString suffix : {QString("/responses"), QString("/chat/completions")})
        if (path.endsWith(suffix)) path.chop(suffix.size());
    url.setPath(path + (models ? "/models" : responses ? "/responses" : "/chat/completions"));
    return url;
}

QString ModelService::response(const QJsonObject &object)
{
    const auto choices = object["choices"].toArray();
    if (!choices.isEmpty()) {
        const auto message = choices.first().toObject()["message"].toObject();
        const auto content = message["content"].toString().trimmed();
        if (!content.isEmpty()) return content;
    }
    const auto text = object["output_text"].toString().trimmed();
    if (!text.isEmpty()) return text;
    QStringList parts;
    for (const auto &item : object["output"].toArray())
        for (const auto &block : item.toObject()["content"].toArray()) {
            const auto part = block.toObject()["text"].toString().trimmed();
            if (!part.isEmpty()) parts << part;
        }
    return parts.join('\n');
}

QStringList ModelService::directions(const QString &text)
{
    QStringList result;
    const auto add = [&](const QString &value) {
        const auto label = value.trimmed();
        if (result.size() < 6 && !label.isEmpty() && !result.contains(label, Qt::CaseInsensitive))
            result << label.left(80);
    };
    const auto start = text.indexOf('{');
    const auto end = text.lastIndexOf('}');
    if (start >= 0 && end > start) {
        const auto obj = QJsonDocument::fromJson(text.mid(start, end - start + 1).toUtf8()).object();
        for (const auto &dir : obj["directions"].toArray()) add(dir.toObject()["label"].toString());
        if (result.isEmpty())
            for (const auto &label : obj["labels"].toArray()) add(label.toString());
    }
    if (result.isEmpty()) {
        static const QRegularExpression bullet(QStringLiteral(R"(^[-*•]\s+【?([^】]+)】?$)"));
        for (const auto &line : text.split('\n')) add(bullet.match(line.trimmed()).captured(1));
    }
    return result;
}

void ModelService::cancel()
{
    if (m_reply) m_reply->abort();
}

void ModelService::request(Operation action, const ModelOptions &settings, const QString &text,
                           const QString &direction)
{
    if (busy()) return;
    const auto url = endpoint(settings.url, action == Models);
    const bool judgment = action == Analyze || action == Generate;
    QString problem;
    if (judgment && !settings.enabled) problem = tr("请先在 AI 设置中启用模型调用。");
    else if (!url.isValid()) problem = tr("请填写 HTTPS 地址，本机服务也可使用 HTTP。");
    else if (settings.key.trimmed().isEmpty() || settings.key.contains('\n') || settings.key.contains('\r')
             || (action != Models && settings.model.trimmed().isEmpty()))
        problem = tr("请检查 API 密钥和模型名称。");
    else if (judgment && (text.trimmed().isEmpty() || text.size() > 50000))
        problem = tr("原文长度须在 1 到 50000 字之间。");
    else if (action == Generate && direction.trimmed().isEmpty()) problem = tr("请先选择方向。");
    if (!problem.isEmpty()) {
        emit finished(action, {}, {}, problem);
        return;
    }
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Authorization", "Bearer " + settings.key.trimmed().toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const int timeout = qBound(5, settings.timeout, 300) * 1000;
    req.setTransferTimeout(timeout);
    if (action == Models) {
        m_reply = m_network.get(req);
    } else {
        QString system, user;
        if (action == Analyze) {
            system = R"(根据用户原文推荐 3 到 6 个简短的可执行处理方向。只返回 JSON，格式为 {"directions":[{"label":"正式回复"}]}。不要复述原文或生成正文。)";
            user = text.trimmed();
        } else if (action == Generate) {
            system = "你是写作助手。按指定方向处理用户原文，只输出可直接使用的简体中文正文，不要编造事实。";
            user = "处理方向：" + direction + "\n原文：\n" + text.trimmed();
        } else {
            user = "请仅回复 OK";
        }
        const bool responses = url.path().endsWith("/responses");
        QJsonArray messages;
        if (!system.isEmpty()) messages.append(QJsonObject{{"role", "system"}, {"content", system}});
        messages.append(QJsonObject{{"role", "user"}, {"content", user}});
        QJsonObject body{{"model", settings.model}, {"stream", false}};
        body[responses ? "input" : "messages"] = messages;
        body[responses ? "max_output_tokens" : "max_tokens"] = action == Generate ? 4096 : action == Analyze ? 768 : 64;
        m_reply = m_network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    }
    auto *reply = m_reply.data();
    QTimer::singleShot(timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 2 * 1024 * 1024) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, action] {
        m_reply.clear();
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString output, error;
        QStringList choices;
        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            error = status ? tr("接口调用失败（HTTP %1），请检查配置或额度。").arg(status)
                           : tr("请求已取消、超时或连接失败。");
        } else {
            const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
            if (action == Models) {
                for (const auto &item : obj["data"].toArray()) {
                    const auto model = item.toObject()["id"].toString().trimmed();
                    if (!model.isEmpty()) choices << model;
                }
                choices.removeDuplicates();
                choices.sort();
                if (choices.isEmpty()) error = tr("没有可用模型。");
            } else {
                output = response(obj);
                if (output.isEmpty()) error = tr("模型未返回正文。");
                else if (action == Analyze) {
                    choices = directions(output);
                    if (choices.isEmpty()) error = tr("未能解析方向，请重新分析。");
                }
            }
        }
        emit finished(action, output, choices, error);
    });
}

} // namespace jy
