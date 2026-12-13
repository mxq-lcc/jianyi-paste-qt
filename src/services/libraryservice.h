#pragma once

#include "services/snapshotwriter.h"
#include <QObject>

namespace jy {

class LibraryService final : public QObject {
    Q_OBJECT
public:
    explicit LibraryService(const QString &file, QObject *parent = nullptr);
    bool load(QString &error);
    bool open(const QString &file, bool copyIfMissing, QString &error);
    QString file() const { return m_writer.file(); }
    bool flush(QString &error) { return m_writer.flush(error); }
    const Entries &items() const { return m_items; }
    bool save(Entry entry, QString &error);
    bool remove(const QString &id, QString &error);
    bool increment(const QString &id, QString &error);
    bool move(const QString &from, const QString &to, QString &error);
    int merge(const Entries &incoming, QString &error);
    static QStringList categories(const Entries &items, const QStringList &preferred = {});
    static Entries filter(const Entries &items, const QString &query, const QString &category,
                          bool frequency = false, bool history = false);
    static Entries parse(const QByteArray &json, QString &error);
    static QByteArray serialize(const Entries &items, bool backup = false);
    static Entries presets(QString &error);

signals:
    void changed();
    void countChanged(const QString &id, int count);
    void failed(const QString &error);

private:
    bool read(const QString &file, QString &error);
    bool commit(Entries next, QString &error);
    Entries m_items;
    SnapshotWriter m_writer;
};

} // namespace jy
