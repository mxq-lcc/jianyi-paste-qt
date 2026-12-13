#pragma once

#include <QWidget>

class QLabel;
class QPushButton;

namespace jy {

class FramelessTitleBar : public QWidget {
    Q_OBJECT
public:
    explicit FramelessTitleBar(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setMaximized(bool maximized);

signals:
    void minimizeClicked();
    void maximizeClicked();
    void closeClicked();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QLabel *m_title = nullptr;
    QPushButton *m_maximize = nullptr;
    QPoint m_dragPos;
    bool m_dragging = false;
};

} // namespace jy
