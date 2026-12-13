#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>

namespace jy {

struct ModelOptions {
    QString url, model, key;
    int timeout = 60;
    bool enabled = false;
};

class ModelService final : public QObject {
    Q_OBJECT
public:
    enum Operation { Models, Test, Analyze, Generate };
    explicit ModelService(QObject *parent = nullptr) : QObject(parent) {}
    void request(Operation action, const ModelOptions &settings, const QString &text = {},
                 const QString &direction = {});
    void cancel();
    bool busy() const { return m_reply != nullptr; }
    static QUrl endpoint(const QString &base, bool models = false);
    static QString response(const QJsonObject &object);
    static QStringList directions(const QString &text);

signals:
    void finished(Operation action, const QString &text, const QStringList &choices, const QString &error);

private:
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
};

} // namespace jy
