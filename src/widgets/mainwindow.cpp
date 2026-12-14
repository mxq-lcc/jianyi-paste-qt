#include "widgets/mainwindow.h"
#include "managers/orbitmanager.h"
#include "widgets/framelesstitlebar.h"
#include "widgets/pages/aipage.h"
#include "widgets/pages/exchangepage.h"
#include "widgets/pages/librarypage.h"
#include "widgets/pages/settingspage.h"
#include "widgets/ui.h"
#include "widgets/workarea.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QListWidget>
#include <QScreen>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QWindow>

namespace jy {

MainWindow::MainWindow(OrbitManager *manager, ThemeManager *theme)
{
    setWindowTitle(tr("简一星环贴"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    resize(QSize(1180, 774).boundedTo(screen()->availableGeometry().size() - QSize(24, 24)));
    auto *root = new QWidget;
    root->setObjectName("rootShell");
    setCentralWidget(root);
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    m_title = new FramelessTitleBar;
    layout->addWidget(m_title);
    auto *main = new QHBoxLayout;
    main->setSpacing(0);
    layout->addLayout(main, 1);
    auto *side = new QFrame;
    side->setObjectName("sideRail");
    side->setFixedWidth(206);
    auto *rail = new QVBoxLayout(side);
    rail->setContentsMargins(16, 22, 16, 16);
    rail->setSpacing(6);
    auto *brand = ui::label(tr("JianYi"), "sideBrand");
    brand->setIndent(9);
    auto *sub = ui::label(tr("桌面速贴工作台"), "muted");
    sub->setIndent(9);
    rail->addWidget(brand);
    rail->addWidget(sub);
    rail->addSpacing(14);
    m_nav = new QListWidget;
    m_nav->setObjectName("sideNav");
    m_nav->setIconSize({19, 19});
    m_nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_nav->setSpacing(1);
    const QStringList icons{"library", "history", "preset", "io", "settings", "ai"};
    const QStringList titles{tr("词条管理"), tr("复制记录"), tr("预置词库"), tr("导入导出"), tr("偏好设置"), tr("AI 设置")};
    for (const auto &title : titles) {
        auto *item = new QListWidgetItem(title, m_nav);
        item->setSizeHint({0, 46});
    }
    auto refreshIcons = [this, icons] {
        for (int i = 0; i < icons.size(); ++i)
            m_nav->item(i)->setIcon(ThemeManager::icon(icons[i], i == m_nav->currentRow() ?
                QColor(ThemeManager::dark() ? "#6cddc5" : "#0b766c") : QColor()));
    };
    rail->addWidget(m_nav, 1);
    auto *quick = ui::button(tr("打开速贴"), "primary", "copy");
    auto *judge = ui::button(tr("AI 判断"), {}, "ai");
    auto *status = ui::label({}, "hint");
    status->setWordWrap(true);
    status->setAlignment(Qt::AlignCenter);
    auto update = [status, manager] {
        const auto &config = manager->config;
        const bool active = config.get("recordText").toBool(true) || config.get("recordImage").toBool(true)
                            || config.get("recordFiles").toBool(true);
        status->setText(active && !manager->clipboard.paused() ? tr("复制记录已开启") : tr("复制记录已暂停"));
    };
    update();
    rail->addWidget(quick);
    rail->addWidget(judge);
    rail->addSpacing(9);
    rail->addWidget(status);
    main->addWidget(side);
    m_stack = new QStackedWidget;
    m_stack->setObjectName("pages");
    m_stack->addWidget(new LibraryPage(manager, LibraryPage::Snippets));
    m_stack->addWidget(new LibraryPage(manager, LibraryPage::History));
    m_stack->addWidget(new LibraryPage(manager, LibraryPage::Presets));
    m_stack->addWidget(new ExchangePage(manager));
    m_stack->addWidget(new SettingsPage(manager));
    m_stack->addWidget(new AiSettingsPage(manager));
    // 极小的逻辑工作区允许滚动到页底，标题栏和导航保持可用。
    auto *viewport = new QScrollArea;
    viewport->setFrameShape(QFrame::NoFrame);
    viewport->setWidgetResizable(true);
    viewport->setWidget(m_stack);
    m_stack->setAutoFillBackground(false);
    main->addWidget(viewport, 1);
    m_grip = new QSizeGrip(this);
    m_grip->setFixedSize(16, 16);
    connect(&manager->config, &ConfigManager::changed, this, update);
    connect(&manager->clipboard, &ClipboardService::pauseChanged, this, update);
    connect(manager, &OrbitManager::guideRequested, this, &MainWindow::guide);
    connect(theme, &ThemeManager::changed, this, refreshIcons);
    connect(m_nav, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_nav, &QListWidget::currentRowChanged, this, refreshIcons);
    connect(quick, &QPushButton::clicked, this, [manager] { emit manager->quickRequested(0); });
    connect(judge, &QPushButton::clicked, this, [manager] { emit manager->quickRequested(2); });
    connect(m_title, &FramelessTitleBar::minimizeClicked, this, &MainWindow::showMinimized);
    connect(m_title, &FramelessTitleBar::maximizeClicked, this, [this] {
        if (isMaximized()) showNormal();
        else showMaximized();
    });
    connect(m_title, &FramelessTitleBar::closeClicked, this, &MainWindow::close);
    m_nav->setCurrentRow(0);
    followScreen(screen());
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (auto *handle = windowHandle())
        connect(handle, &QWindow::screenChanged, this, &MainWindow::followScreen, Qt::UniqueConnection);
    followScreen(screen());
}

void MainWindow::followScreen(QScreen *target)
{
    disconnect(m_areaChanged);
    if (!target) return;
    m_areaChanged = connect(target, &QScreen::availableGeometryChanged, this, &MainWindow::fitWorkArea);
    fitWorkArea(target->availableGeometry());
}

void MainWindow::fitWorkArea(const QRect &area)
{
    if (area.isEmpty()) return;
    const auto limit = (area.size() - QSize(24, 24)).expandedTo(QSize(1, 1));
    setMinimumSize(QSize(930, 560).boundedTo(limit));
    if (isMaximized() || isFullScreen() || isMinimized()) return;
    if (width() > area.width() || height() > area.height()) resize(size().boundedTo(limit));
    if (isVisible() && !area.contains(geometry()))
        move(ui::boundedPosition(area, size(), pos()));
}

void MainWindow::showPage(int index)
{
    if (index >= 0 && index < m_stack->count()) m_nav->setCurrentRow(index);
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
}

void MainWindow::guide()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("使用指南"));
    auto *layout = ui::page(&dialog);
    layout->addWidget(ui::label(tr("开始使用简一星环贴"), "heading"));
    auto *help = ui::label(tr("点击上方叶片打开提示词库，右下查看复制记录，左下进行 AI 判断。拖动可调整悬浮球位置，右键可打开设置。\n\n在速贴菜单中输入关键词或拼音首字母，用方向键选中，回车复制。Tab 切换分类，Ctrl+Tab 切换词库与记录，Esc 收起菜单。\n\n管理页可新增词条、添加图片或插入 {日期} 和 {姓名} 等字段。右键复制记录可将它存为词条。\n\n在偏好设置中可关闭记录收集或自动粘贴。关闭窗口后仍会在托盘运行，右键托盘图标可退出。"));
    help->setFixedWidth(460);
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *done = ui::button(tr("知道了"), "primary");
    layout->addWidget(done, 0, Qt::AlignRight);
    connect(done, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        hide();
        event->ignore();
    } else {
        event->accept();
        qApp->quit();
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (m_nav) m_nav->parentWidget()->setFixedWidth(width() < 1040 ? 178 : 206);
    if (m_grip) m_grip->move(width() - 18, height() - 18);
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && m_title) {
        m_title->setMaximized(isMaximized());
        m_grip->setVisible(!isMaximized());
        if (isVisible() && screen()) fitWorkArea(screen()->availableGeometry());
    }
}

} // namespace jy
