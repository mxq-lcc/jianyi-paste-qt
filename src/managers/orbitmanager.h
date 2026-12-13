#pragma once

#include "core/configmanager.h"
#include "services/clipboardservice.h"
#include "services/exchangeservice.h"
#include "services/libraryservice.h"
#include "services/modelservice.h"

namespace jy {

class OrbitManager final : public QObject {
    Q_OBJECT
public:
    explicit OrbitManager(const QString &directory);
    bool load(QString &error);
    bool selectLibraryDirectory(const QString &directory);
    bool update(const QJsonObject &changes);
    ModelOptions options() const;
    bool saveModel(const ModelOptions &options);
    bool copy(Entry entry, const QHash<QString, QString> &fields = {}, bool snippet = false);
    bool save(const Entry &entry);
    bool remove(const QString &id, bool history);
    bool pin(const QString &id);
    bool clearHistory();
    void reorder(const QString &from, const QString &to);
    int merge(const Entries &entries);
    QStringList categories() const;

    ConfigManager config;
    LibraryService library;
    ClipboardService clipboard;
    ExchangeService exchange;

signals:
    void failed(const QString &text);
    void copied();
    void pasteRequested(quint32 sequence);
    void manageRequested(int page);
    void quickRequested(int zone);
    void ballVisibilityRequested(bool visible);
    void hotkeysRequested(const QString &library, const QString &history);
    void hotkeyStatus(const QString &message);
    void resetBall();
    void guideRequested();

private:
    bool report(bool ok, const QString &error);
    QString m_modelKey;
};

} // namespace jy
