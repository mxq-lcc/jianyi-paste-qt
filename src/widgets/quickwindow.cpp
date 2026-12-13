#include "widgets/quickwindow.h"
#include "managers/orbitmanager.h"
#include "widgets/pages/aipage.h"
#include "widgets/pages/librarypage.h"
#include "widgets/ui.h"

#include <QApplication>
#include <QMouseEvent>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QWindow>

namespace jy {

QuickWindow::QuickWindow(OrbitManager *manager, bool ai)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setWindowTitle(ai ? tr("AI 判断") : tr("简一星环贴 · 速贴菜单"));
    setObjectName(ai ? "aiWindow" : "quickWindow");
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *shell = new QFrame;
    shell->setObjectName("quickShell");
    outer->addWidget(shell);
    auto *layout = new QVBoxLayout(shell);
    layout->setContentsMargins(18, 14, 16, 14);
    layout->setSpacing(12);
    connect(new QShortcut(Qt::Key_Escape, this), &QShortcut::activated, this, &QWidget::hide);
    if (ai) {
        m_ai = new AiPage(manager);
        layout->addWidget(m_ai);
        return;
    }
    auto *row = new QHBoxLayout;
    auto *close = ui::button(tr("×"), "windowCloseButton");
    close->setToolTip(tr("收起  Esc"));
    close->setAccessibleName(tr("收起"));
    close->setFixedSize(30, 30);
    connect(close, &QPushButton::clicked, this, &QWidget::hide);
    layout->addLayout(row);
    m_tabs = new QTabBar;
    m_tabs->setObjectName("quickTabs");
    m_tabs->setDrawBase(false);
    m_tabs->addTab(ThemeManager::icon("library"), tr("提示词库"));
    m_tabs->addTab(ThemeManager::icon("history"), tr("复制记录"));
    row->addWidget(m_tabs);
    row->addStretch();
    auto *create = ui::button(tr("新增"), {}, "plus");
    auto *settings = ui::button(tr("管理"), {}, "settings");
    auto *judge = ui::button(tr("AI 判断"), "quiet", "ai");
    for (auto *b : {judge, create, settings, close}) row->addWidget(b);
    m_stack = new QStackedWidget;
    layout->addWidget(m_stack, 1);
    auto *library = new LibraryPage(manager, LibraryPage::Snippets, true);
    auto *history = new LibraryPage(manager, LibraryPage::History, true);
    for (auto *page : {library, history}) {
        m_stack->addWidget(page);
        connect(page, &LibraryPage::picked, this, [this, manager] {
            hide();
            if (manager->config.get("autopaste").toBool(true))
                emit manager->pasteRequested(manager->clipboard.sequence());
        });
    }
    connect(create, &QPushButton::clicked, library, &LibraryPage::addEntry);
    connect(judge, &QPushButton::clicked, this, [manager] { emit manager->quickRequested(2); });
    connect(settings, &QPushButton::clicked, this, [this, manager] { emit manager->manageRequested(zone()); });
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int index) {
        m_stack->setCurrentIndex(index);
        static_cast<LibraryPage *>(m_stack->currentWidget())->focusSearch();
        emit activeZone(index);
    });
    connect(new QShortcut(QKeySequence("Ctrl+Tab"), this), &QShortcut::activated, this,
            [this] { m_tabs->setCurrentIndex(1 - zone()); });
}

int QuickWindow::zone() const
{
    return m_ai ? 2 : m_tabs->currentIndex();
}

QPoint QuickWindow::position(const QRect &anchor, const QSize &size, const QRect &available)
{
    int x = anchor.right() + 12;
    if (x + size.width() > available.right()) x = anchor.left() - size.width() - 12;
    const int maxX = qMax(available.left(), available.right() - size.width() + 1);
    const int maxY = qMax(available.top(), available.bottom() - size.height() + 1);
    return {qBound(available.left(), x, maxX), qBound(available.top(), anchor.top(), maxY)};
}

void QuickWindow::openAt(int target, const QRect &anchor)
{
    auto *screen = QApplication::screenAt(anchor.center());
    if (!screen) screen = QApplication::primaryScreen();
    const auto available = screen->availableGeometry().adjusted(6, 6, -6, -6);
    const auto desired = m_ai ? QSize(660, 580) : QSize(790, 552);
    resize(desired.boundedTo(available.size()));
    move(position(anchor, size(), available));
    if (m_tabs) m_tabs->setCurrentIndex(target);
    show();
    raise();
    activateWindow();
    if (m_ai) m_ai->focusInput();
    else static_cast<LibraryPage *>(m_stack->currentWidget())->focusSearch();
    emit activeZone(zone());
}

void QuickWindow::hideEvent(QHideEvent *event)
{
    emit activeZone(-1);
    QWidget::hideEvent(event);
}

void QuickWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}

void QuickWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() != QEvent::ActivationChange || isActiveWindow()) return;
    QTimer::singleShot(180, this, [this] {
        if (isVisible() && !isActiveWindow() && !QApplication::activeModalWidget()
            && !QApplication::activePopupWidget() && !(m_ai && m_ai->busy())) hide();
    });
}

void QuickWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && event->pos().y() < 58 && windowHandle())
        windowHandle()->startSystemMove();
    QWidget::mousePressEvent(event);
}

} // namespace jy
