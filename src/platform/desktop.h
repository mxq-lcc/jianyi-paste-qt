#pragma once

#include <QAbstractNativeEventFilter>
#include <QKeySequence>
#include <QObject>

namespace jy {

class Desktop final : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    Desktop();
    ~Desktop() override;
    QStringList bind(const QString &library, const QString &history);
    void rememberTarget();
    static quint32 clipboardSequence();
    void paste(quint32 sequence);
    static QByteArray protect(const QByteArray &data, bool decrypt, QString &error);

signals:
    void triggered(bool history);
    void pasteFailed();
    void clipboardReplaced();

private:
    void unbind();
    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override;
    QList<int> m_ids;
    quintptr m_target = 0;
};

} // namespace jy
