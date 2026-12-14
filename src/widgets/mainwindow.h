#pragma once

#include <QMainWindow>

class QListWidget;
class QSizeGrip;
class QStackedWidget;

namespace jy {
class FramelessTitleBar;
class OrbitManager;
class ThemeManager;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(OrbitManager *manager, ThemeManager *theme);
    void showPage(int index);
    void guide();

protected:
    void closeEvent(QCloseEvent *) override;
    void showEvent(QShowEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void changeEvent(QEvent *) override;

private:
    void followScreen(QScreen *screen);
    void fitWorkArea(const QRect &area);
    QMetaObject::Connection m_areaChanged;
    FramelessTitleBar *m_title = nullptr;
    QListWidget *m_nav = nullptr;
    QStackedWidget *m_stack;
    QSizeGrip *m_grip = nullptr;
};

} // namespace jy
