#pragma once

#include <QElapsedTimer>
#include <QSvgRenderer>
#include <QTimer>
#include <QWidget>

namespace jy {
class OrbitManager;

class BallWindow final : public QWidget {
    Q_OBJECT
public:
    explicit BallWindow(OrbitManager *manager);
    static int zoneAt(QPointF position, int size);
    void setActiveZone(int zone);
    void resetPosition();

signals:
    void openRequested(int zone);
    void quitRequested();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void fitPosition(QScreen *target = nullptr);
    void refresh();
    OrbitManager *m_manager;
    QSvgRenderer m_clover;
    QTimer m_tick;
    QElapsedTimer m_clock;
    QImage m_custom;
    QPoint m_offset, m_initial;
    int m_active = -1, m_hover = -1, m_pressed = -1;
    bool m_dragging = false;
};

} // namespace jy
