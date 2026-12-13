#include "widgets/framelesstitlebar.h"

#include <QApplication>
#include <QIcon>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QWindow>

namespace jy {

FramelessTitleBar::FramelessTitleBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("titleBar"));
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(52);

    auto *mark = new QLabel(this);
    mark->setPixmap(QApplication::windowIcon().pixmap(QSize(32, 32), devicePixelRatioF()));
    mark->setFixedSize(32, 32);

    m_title = new QLabel(tr("简一星环贴"), this);
    m_title->setObjectName(QStringLiteral("titleLabel"));

    auto *tag = new QLabel(tr("JianYi Orbit"), this);
    tag->setObjectName(QStringLiteral("titleTag"));
    tag->setFixedHeight(24);

    auto *minBtn = new QPushButton(QStringLiteral("—"), this);
    m_maximize = new QPushButton(this);
    m_maximize->setObjectName("windowButton");
    m_maximize->setFixedSize(40, 30);
    m_maximize->setCursor(Qt::PointingHandCursor);
    setMaximized(false);
    auto *closeBtn = new QPushButton(QStringLiteral("×"), this);
    minBtn->setToolTip(tr("最小化"));
    minBtn->setAccessibleName(minBtn->toolTip());
    closeBtn->setToolTip(tr("隐藏到系统托盘，任务继续运行"));
    closeBtn->setAccessibleName(closeBtn->toolTip());
    minBtn->setObjectName(QStringLiteral("windowButton"));
    closeBtn->setObjectName(QStringLiteral("windowCloseButton"));
    minBtn->setFixedSize(40, 30);
    closeBtn->setFixedSize(40, 30);
    minBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setCursor(Qt::PointingHandCursor);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 0, 10, 0);
    layout->setSpacing(10);
    layout->addWidget(mark);
    layout->addWidget(m_title);
    layout->addWidget(tag);
    layout->addStretch();
    layout->addWidget(minBtn);
    layout->addWidget(m_maximize);
    layout->addWidget(closeBtn);

    connect(minBtn, &QPushButton::clicked, this, &FramelessTitleBar::minimizeClicked);
    connect(m_maximize, &QPushButton::clicked, this, &FramelessTitleBar::maximizeClicked);
    connect(closeBtn, &QPushButton::clicked, this, &FramelessTitleBar::closeClicked);
}

void FramelessTitleBar::setTitle(const QString &title)
{
    m_title->setText(title);
}

void FramelessTitleBar::setMaximized(bool maximized)
{
    m_maximize->setText(maximized ? QStringLiteral("❐") : QStringLiteral("□"));
    m_maximize->setToolTip(maximized ? tr("还原窗口") : tr("最大化"));
    m_maximize->setAccessibleName(m_maximize->toolTip());
}

void FramelessTitleBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = false;
        emit maximizeClicked();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void FramelessTitleBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        if (auto *win = window()->windowHandle(); win && win->startSystemMove()) {
            event->accept();
            return;
        }
        m_dragging = !window()->isMaximized();
        m_dragPos = event->globalPosition().toPoint();
    }
    QWidget::mousePressEvent(event);
}

void FramelessTitleBar::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        if (auto *win = window()->windowHandle()) {
            const QPoint delta = event->globalPosition().toPoint() - m_dragPos;
            win->setPosition(win->position() + delta);
            m_dragPos = event->globalPosition().toPoint();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void FramelessTitleBar::mouseReleaseEvent(QMouseEvent *event)
{
    m_dragging = false;
    QWidget::mouseReleaseEvent(event);
}

} // namespace jy
