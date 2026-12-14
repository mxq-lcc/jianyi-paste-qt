#pragma once

#include "core/entry.h"
#include <QNetworkAccessManager>

namespace jy {

class ExchangeService final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    static Entries importFile(const QString &path, QString &error, bool restore = false,
                              QList<int> *skippedImages = nullptr);
    static bool exportFile(const Entries &entries, const QString &path, QString &error);
    void fetchPresets();
    void checkRelease();
    static bool newerQtPackage(const QJsonObject &release, const QString &current);

signals:
    void received(const Entries &items, const QString &error);
    void releaseChecked(const QString &message, bool available);

private:
    QNetworkAccessManager m_network;
};

} // namespace jy
