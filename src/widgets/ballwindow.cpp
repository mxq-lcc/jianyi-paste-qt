#include "widgets/ballwindow.h"
#include "widgets/workarea.h"
#include "managers/orbitmanager.h"

#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <cmath>

namespace jy {

BallWindow::BallWindow(OrbitManager *manager)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus),
      m_manager(manager)
{
    setObjectName("ballWindow");
    setWindowTitle(tr("简一星环贴 · 悬浮球"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    m_clock.start();
    m_tick.setInterval(100);
    connect(&m_tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    connect(&manager->config, &ConfigManager::changed, this, [this](const QJsonObject &keys) {
        if (keys.contains("ballSize") || keys.contains("opacity") || keys.contains("skin")
            || keys.contains("customIcon") || keys.contains("showBall")) refresh();
    });
    auto watch = [this](QScreen *s) {
        connect(s, &QScreen::availableGeometryChanged, this, [this] { fitPosition(); });
    };
    for (auto *s : QApplication::screens()) watch(s);
    connect(qApp, &QGuiApplication::screenAdded, this, watch);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this] { fitPosition(); });
    refresh();
    const auto x = manager->config.get("ballX"), y = manager->config.get("ballY");
    const QPoint saved(x.toInt(), y.toInt());
    if (x.isDouble() && y.isDouble()) {
        move(saved);
        fitPosition();
    } else resetPosition();
}

void BallWindow::fitPosition(QScreen *target)
{
    if (!target) target = QApplication::screenAt(geometry().center());
    if (!target) return resetPosition();
    move(ui::boundedPosition(target->availableGeometry(), size(), pos()));
}

void BallWindow::resetPosition()
{
    const auto *primary = QApplication::primaryScreen();
    if (!primary) return;
    const auto area = primary->availableGeometry();
    const QPoint home(area.right() - width() - 30, area.center().y() - height() / 2);
    move(ui::boundedPosition(area, size(), home));
}

void BallWindow::refresh()
{
    const auto &config = m_manager->config;
    const int size = qBound(32, config.get("ballSize").toInt(56), 128);
    auto *previous = QApplication::screenAt(geometry().center());
    setFixedSize(size, size);
    fitPosition(previous);
    setWindowOpacity(qBound(0.3, config.get("opacity").toDouble(0.92), 1.0));
    const int skin = qBound(0, config.get("skin").toInt(), 5);
    m_custom = skin == 5 ? ClipboardService::decode(config.get("customIcon").toString()) : QImage{};
    QFile file(":/icons/clover.svg");
    if (file.open(QIODevice::ReadOnly)) {
        auto svg = file.readAll();
        const QList<QList<QByteArray>> palettes{
            {"#78b969","#15734b","#4cab67"}, {"#6cc6ff","#175bad","#389ae7"},
            {"#b498fe","#6335b5","#9166ef"}, {"#ffc073","#c74938","#f18157"},
            {"#9caabb","#273346","#63748c"}
        };
        for (int i = 0; i < 3; ++i) {
            svg.replace(palettes.first()[i], palettes.value(skin, palettes.first())[i]);
            const auto pos = svg.indexOf("<path ", i == 0 ? 0 : svg.indexOf("id=\"p" + QByteArray::number(i - 1) + "\""));
            if (pos >= 0) svg.insert(pos + 6, "id=\"p" + QByteArray::number(i) + "\" ");
        }
        m_clover.load(svg);
    }
    const bool show = config.get("showBall").toBool(true);
    setVisible(show);
    if (show && m_custom.isNull()) m_tick.start();
    else m_tick.stop();
    update();
}

int BallWindow::zoneAt(QPointF position, int size)
{
    const auto p = position - QPointF(size / 2.0, size / 2.0);
    if (p.isNull()) return 0;
    const double angle = qRadiansToDegrees(std::atan2(p.y(), p.x()));
    return angle >= -150 && angle < -30 ? 0 : angle >= -30 && angle < 90 ? 1 : 2;
}

void BallWindow::setActiveZone(int zone)
{
    m_active = zone;
    update();
}

void BallWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!m_custom.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(rect(), m_custom);
        return;
    }
    const int active = m_active >= 0 ? m_active : m_hover;
    p.scale(width() / 160.0, height() / 160.0);
    for (int i = 0; i < 3; ++i) {
        const auto id = QString("p%1").arg(i);
        const auto rect = m_clover.boundsOnElement(id);
        const double factor = active < 0 ? 1.0 : active == i ? 1.16 : 0.86;
        p.save();
        p.translate(rect.center());
        p.scale(factor, factor);
        p.translate(-rect.center());
        const auto pulse = std::sin(m_clock.elapsed() / 764.0 + i * 2.094);
        p.setOpacity((active < 0 || active == i ? 1.0 : 0.72) * (0.92 + 0.08 * pulse));
        m_clover.render(&p, id, rect);
        p.restore();
    }
}

void BallWindow::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    m_pressed = zoneAt(e->position(), width());
    m_initial = e->globalPosition().toPoint();
    m_offset = m_initial - pos();
    m_dragging = false;
}

void BallWindow::mouseMoveEvent(QMouseEvent *e)
{
    if (m_pressed >= 0 && e->buttons() & Qt::LeftButton) {
        const auto pt = e->globalPosition().toPoint();
        if ((pt - m_initial).manhattanLength() > QApplication::startDragDistance()) m_dragging = true;
        if (m_dragging) move(pt - m_offset);
        return;
    }
    m_hover = zoneAt(e->position(), width());
    setToolTip(QStringList{tr("提示词库"), tr("复制记录"), tr("AI 判断")}.at(m_hover));
    update();
}

void BallWindow::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || m_pressed < 0) return;
    if (m_dragging) {
        fitPosition(QApplication::screenAt(e->globalPosition().toPoint()));
        m_manager->update({{"ballX", x()}, {"ballY", y()}});
    } else emit openRequested(m_pressed);
    m_pressed = -1;
    m_dragging = false;
}

void BallWindow::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

void BallWindow::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu menu;
    menu.addAction(tr("词条管理"), this, [this] { emit m_manager->manageRequested(0); });
    menu.addAction(tr("偏好设置"), this, [this] { emit m_manager->manageRequested(4); });
    menu.addAction(tr("隐藏悬浮球"), this, [this] { emit m_manager->ballVisibilityRequested(false); });
    menu.addSeparator();
    menu.addAction(tr("退出"), this, &BallWindow::quitRequested);
    menu.exec(e->globalPos());
}

} // namespace jy
