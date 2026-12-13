#include "core/configmanager.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace jy {

ConfigManager::ConfigManager(const QString &directory, QObject *parent)
    : QObject(parent), m_directory(directory)
{
}

QString ConfigManager::path(const QString &file) const
{
    return QDir(m_directory).filePath(file);
}

bool ConfigManager::load(QString &error)
{
    if (!QDir().mkpath(m_directory)) {
        error = tr("无法创建数据目录 %1").arg(m_directory);
        return false;
    }
    const auto file = path("settings.json");
    if (QFile::exists(file)) {
        const auto doc = QJsonDocument::fromJson(read(file, error));
        if (!doc.isObject()) {
            if (error.isEmpty()) error = tr("设置文件损坏，请检查 %1").arg(file);
            return false;
        }
        m_settings = doc.object();
    }
    return true;
}

bool ConfigManager::update(const QJsonObject &changes, QString &error)
{
    auto next = m_settings;
    for (auto it = changes.begin(); it != changes.end(); ++it)
        next.insert(it.key(), it.value());
    if (next == m_settings) return true;
    if (!write(path("settings.json"), QJsonDocument(next).toJson(), error)) return false;
    m_settings = next;
    emit changed(changes);
    return true;
}

QByteArray ConfigManager::read(const QString &path, QString &error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return {};
    }
    const auto bytes = file.readAll();
    if (file.error() != QFile::NoError) {
        error = file.errorString();
        return {};
    }
    return bytes;
}

bool ConfigManager::write(const QString &path, const QByteArray &data, QString &error)
{
    error.clear();
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        error = tr("未能保存 %1，%2").arg(path, file.errorString());
        return false;
    }
    return true;
}

} // namespace jy
