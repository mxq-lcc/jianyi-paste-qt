#include "managers/orbitmanager.h"
#include "platform/desktop.h"
#include "utils/template.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>

namespace jy {

OrbitManager::OrbitManager(const QString &directory)
    : config(directory), library(config.path("snippets.json")), clipboard(&config)
{
    connect(&clipboard, &ClipboardService::failed, this, &OrbitManager::failed);
    connect(&library, &LibraryService::failed, this, &OrbitManager::failed);
    connect(this, &OrbitManager::ballVisibilityRequested, this, [this](bool show) {
        update({{"showBall", show}});
    });
}

bool OrbitManager::load(QString &error)
{
    if (!config.load(error)) return false;
    const auto custom = config.get("libraryDirectory").toString();
    if (custom.isEmpty()) {
        if (!library.load(error)) return false;
    } else if (!library.open(QDir(custom).filePath("orbit-snippets.json"), false, error)) {
        return false;
    }
    if (!clipboard.load(error)) emit failed(error);
    const auto encrypted = config.get("modelCredential").toString();
    if (!encrypted.isEmpty()) {
        const auto data = Desktop::protect(QByteArray::fromBase64(encrypted.toLatin1()), true, error);
        const auto secret = QJsonDocument::fromJson(data).object();
        if (!error.isEmpty() || secret["endpoint"] != config.get("baseUrl"))
            emit failed(tr("无法读取当前接口的密钥，请在 AI 设置中重新输入。"));
        else m_modelKey = secret["key"].toString();
    }
    error.clear();
    return true;
}

bool OrbitManager::selectLibraryDirectory(const QString &directory)
{
    const QString previous = library.file();
    const auto file = directory.isEmpty() ? config.path("snippets.json") : QDir(directory).filePath("orbit-snippets.json");
    if (previous == file) return true;
    QString error;
    if (!library.open(file, true, error)) return report(false, error);
    if (config.update({{"libraryDirectory", directory}}, error)) return true;
    const auto failure = error;
    if (!library.open(previous, false, error)) emit failed(error);
    return report(false, failure);
}

bool OrbitManager::report(bool ok, const QString &error)
{
    if (!ok) emit failed(error);
    return ok;
}

bool OrbitManager::update(const QJsonObject &changes)
{
    QString error;
    return report(config.update(changes, error), error);
}

ModelOptions OrbitManager::options() const
{
    return {config.get("baseUrl").toString(), config.get("model").toString("glm-4-flash"),
            m_modelKey, config.get("timeoutSec").toInt(60), config.get("aiEnabled").toBool()};
}

bool OrbitManager::saveModel(const ModelOptions &options)
{
    if ((!options.url.isEmpty() && !ModelService::endpoint(options.url).isValid()) ||
        (options.enabled && (options.url.isEmpty() || options.model.isEmpty() || options.key.isEmpty())))
        return report(false, tr("请检查接口地址、密钥和模型名称。"));

    QString encrypted;
#ifdef Q_OS_WIN
    if (!options.key.isEmpty()) {
        const QJsonObject secret{{"endpoint", options.url}, {"key", options.key}};
        QString error;
        encrypted = QString::fromLatin1(Desktop::protect(QJsonDocument(secret).toJson(), false, error).toBase64());
        if (!error.isEmpty()) return report(false, error);
    }
#endif
    if (!update({{"aiEnabled", options.enabled}, {"baseUrl", options.url}, {"model", options.model},
                 {"timeoutSec", options.timeout}, {"modelCredential", encrypted}})) return false;
    m_modelKey = options.key;
    return true;
}

bool OrbitManager::copy(Entry entry, const QHash<QString, QString> &fields, bool snippet)
{
    if (snippet && !entry.literal && entry.image.isEmpty()) {
        const QString clip = entry.content.contains("剪贴板") ? QGuiApplication::clipboard()->text() : QString{};
        entry.content = Template::expand(entry.content, fields, clip);
    }
    QString error;
    if (!clipboard.put(entry, error)) return report(false, error);
    if (snippet && !library.increment(entry.id, error)) emit failed(error);
    emit copied();
    return true;
}

bool OrbitManager::save(const Entry &entry)
{
    QString error;
    return report(library.save(entry, error), error);
}

bool OrbitManager::remove(const QString &id, bool history)
{
    QString error;
    return report(history ? clipboard.remove(id, error) : library.remove(id, error), error);
}

bool OrbitManager::pin(const QString &id)
{
    QString error;
    return report(clipboard.pin(id, error), error);
}

bool OrbitManager::clearHistory()
{
    QString error;
    return report(clipboard.clear(error), error);
}

void OrbitManager::reorder(const QString &from, const QString &to)
{
    QString error;
    report(library.move(from, to, error), error);
}

int OrbitManager::merge(const Entries &entries)
{
    QString error;
    const int added = library.merge(entries, error);
    report(added >= 0, error);
    return added;
}

QStringList OrbitManager::categories() const
{
    return LibraryService::categories(library.items(), config.get("categories").toVariant().toStringList());
}

} // namespace jy
