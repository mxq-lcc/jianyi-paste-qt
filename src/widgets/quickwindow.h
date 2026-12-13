#pragma once

#include <QWidget>

class QStackedWidget;
class QTabBar;

namespace jy {
class OrbitManager;
class AiPage;
class LibraryPage;

class QuickWindow final : public QWidget {
    Q_OBJECT
public:
    QuickWindow(OrbitManager *manager, bool ai);
    void openAt(int zone, const QRect &anchor);
    int zone() const;
    static QPoint position(const QRect &anchor, const QSize &size, const QRect &available);

signals:
    void activeZone(int zone);

protected:
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_stack = nullptr;
    AiPage *m_ai = nullptr;
};

} // namespace jy
