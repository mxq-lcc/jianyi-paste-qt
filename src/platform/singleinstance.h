#pragma once

#include <QLocalServer>
#include <QLockFile>
#include <QString>

namespace jy {

class SingleInstance final : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(const QString &key);
    bool tryLock();
    bool requestActivation() const;
    bool lockedByOther() const { return m_lock.error() == QLockFile::LockFailedError; }

signals:
    void activationRequested();

private:
    QLockFile m_lock;
    QString m_endpoint;
    QLocalServer m_server;
};

} // namespace jy
