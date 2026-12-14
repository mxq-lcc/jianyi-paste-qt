#pragma once

#include "services/snapshotwriter.h"
#include <QImage>
#include <QObject>

class QMimeData;

namespace jy {
class ConfigManager;

class ClipboardService final : public QObject {
    Q_OBJECT
public:
    explicit ClipboardService(ConfigManager *config, QObject *parent = nullptr);
    bool load(QString &error);
    bool flush(QString &error) { return m_writer.flush(error); }
    quint32 sequence() const { return m_sequence; }
    void start();
    const Entries &items() const { return m_items; }
    QString database() const { return m_writer.file(); }
    bool resolve(Entry &entry, QString &error) const;
    bool cleanup(QString &error);
    qint64 usage() const;
    void pause(int minutes);
    bool paused() const { return m_pause.isActive() || m_blocked; }
    static Entries retained(Entries items, const QJsonObject &prefs);
    bool remove(const QString &id, QString &error);
    bool pin(const QString &id, QString &error);
    bool clear(QString &error);
    bool put(const Entry &entry, QString &error);
    static QString encode(const QImage &image);
    static QImage decode(const QString &data);
    static Entry fromMime(const QMimeData *data, const QJsonObject &preferences);
    static Entries append(Entries items, Entry entry, const QJsonObject &preferences);

signals:
    void changed();
    void pauseChanged(bool paused);
    void saved();
    void failed(const QString &error);

private:
    void releaseSaved();
    bool commit(Entries next, QString &error);
    ConfigManager *m_config;
    Entries m_items;
    SnapshotWriter m_writer;
    QTimer m_expiry, m_pause;
    quint32 m_sequence = 0, m_lastSeen = 0;
    bool m_blocked = false, m_listening = false;
};

} // namespace jy
