#include "platform/singleinstance.h"

#include <QCryptographicHash>
#include <QLocalSocket>
#include <QStandardPaths>

namespace jy {

SingleInstance::SingleInstance(const QString &key)
    : m_lock(QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/" + key + ".lock")
{
    // A running copy may hold the lock for weeks. Rely on process liveness, not age.
    m_lock.setStaleLockTime(0);
    const auto scope = QStandardPaths::writableLocation(QStandardPaths::TempLocation).toUtf8();
    m_endpoint = key + "-" + QString::fromLatin1(QCryptographicHash::hash(scope, QCryptographicHash::Sha256).toHex().left(16));
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (auto *socket = m_server.nextPendingConnection()) {
            socket->disconnectFromServer();
            socket->deleteLater();
        }
        emit activationRequested();
    });
}

bool SingleInstance::tryLock()
{
    if (!m_lock.tryLock(100)) return false;
#ifndef Q_OS_WIN
    QLocalServer::removeServer(m_endpoint);
#endif
    // A missing activation endpoint should never let a second writer through the lock.
    m_server.listen(m_endpoint);
    return true;
}

bool SingleInstance::requestActivation() const
{
    if (!lockedByOther()) return false;
    QLocalSocket socket;
    socket.connectToServer(m_endpoint);
    return socket.state() == QLocalSocket::ConnectedState || socket.waitForConnected(750);
}

} // namespace jy
