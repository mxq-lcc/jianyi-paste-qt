#pragma once

#include <QJsonObject>
#include <QObject>

namespace jy {

class ConfigManager final : public QObject {
    Q_OBJECT
public:
    explicit ConfigManager(const QString &directory, QObject *parent = nullptr);
    bool load(QString &error);
    QString path(const QString &file = {}) const;
    QJsonObject settings() const { return m_settings; }
    QJsonValue get(const QString &key) const { return m_settings.value(key); }
    bool update(const QJsonObject &changes, QString &error);
    static bool write(const QString &path, const QByteArray &data, QString &error);
    static QByteArray read(const QString &path, QString &error);

signals:
    void changed(const QJsonObject &changes);

private:
    QString m_directory;
    QJsonObject m_settings;
};

} // namespace jy
