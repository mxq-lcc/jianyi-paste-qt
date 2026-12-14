#include "managers/orbitmanager.h"
#include "managers/thememanager.h"
#include "platform/desktop.h"
#include "platform/singleinstance.h"
#include "widgets/ballwindow.h"
#include "widgets/mainwindow.h"
#include "widgets/quickwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTimer>
#include <QTranslator>

namespace jy {

class English final : public QTranslator {
public:
    English()
    {
        QFile file(":/en.json");
        if (file.open(QIODevice::ReadOnly)) m_messages = QJsonDocument::fromJson(file.readAll()).object();
    }
    bool isEmpty() const override { return m_messages.isEmpty(); }
    QString translate(const char *, const char *source, const char *, int) const override
    {
        return m_messages.value(QString::fromUtf8(source)).toString();
    }
private:
    QJsonObject m_messages;
};

static QString tr(const char *source)
{
    return QCoreApplication::translate("Orbit", source);
}

static int start(QApplication &app)
{
    QCommandLineParser args;
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"show", tr("显示管理窗口")});
    args.addOption({"background", tr("在托盘启动")});
    args.addOption({"data-dir", tr("指定独立数据目录"), tr("目录")});
    args.addOption({"default-library", tr("切换回原来的本机词库")});
    args.addOption({"smoke-test", tr("在临时目录验证四个窗口后退出")});
    args.process(app);
    const bool smoke = args.isSet("smoke-test");
    std::unique_ptr<QTemporaryDir> temp;
    auto folder = args.value("data-dir");
    if (folder.isEmpty()) folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (smoke) {
        temp = std::make_unique<QTemporaryDir>();
        if (!temp->isValid()) return 2;
        folder = temp->path();
    }
    SingleInstance instance("jianyi-orbit-paste-qt");
    if (!smoke && !instance.tryLock()) {
        if (instance.requestActivation()) return 0;
        QMessageBox::warning(nullptr, tr("简一星环贴"), tr("启动锁不可用，请检查系统托盘和临时目录。"));
        return 1;
    }
    OrbitManager manager(QDir(folder).absolutePath());
    const auto warn = [](const QString &error) {
        QMessageBox::warning(QApplication::activeWindow(), tr("简一星环贴"), error);
    };
    if (!smoke) QObject::connect(&manager, &OrbitManager::failed, &app, warn);
    QString error;
    if (!smoke && args.isSet("default-library")) {
        if (!manager.config.load(error) || !manager.config.update({{"libraryDirectory", ""}}, error)) {
            warn(error);
            return 2;
        }
    }
    if (!manager.load(error)) {
        if (!smoke) warn(error + "\n" + manager.config.path());
        return 2;
    }
    // 临时目录中实际建库并重读，部署缺少 SQLite 插件时返回失败。
    if (smoke && (!manager.clipboard.clear(error) || !manager.clipboard.load(error))) return 5;
    English english;
    if (manager.config.get("language") == "en") app.installTranslator(&english);
    ThemeManager theme(&manager.config);
    MainWindow window(&manager, &theme);
    if (smoke) manager.update({{"showBall", false}});
    BallWindow ball(&manager);
    QuickWindow menu(&manager, false), ai(&manager, true);
    if (smoke) {
        for (QWidget *widget : QList<QWidget *>{&window, &ball, &menu, &ai})
            widget->setAttribute(Qt::WA_DontShowOnScreen);
        manager.update({{"showBall", true}});
    }
    Desktop desktop;
    QSystemTrayIcon tray(app.windowIcon());
    QMenu trayMenu;
    auto *manage = trayMenu.addAction(tr("打开简一星环贴"));
    auto *library = trayMenu.addAction(tr("提示词库"));
    auto *history = trayMenu.addAction(tr("复制记录"));
    auto *judge = trayMenu.addAction(tr("AI 判断"));
    auto *pause = trayMenu.addMenu(tr("暂停收录"));
    for (int minutes : {5, 30, 60}) {
        pause->addAction(tr("%1 分钟").arg(minutes), &manager, [&, minutes] { manager.clipboard.pause(minutes); });
    }
    auto *resume = trayMenu.addAction(tr("恢复收录"), &manager, [&] { manager.clipboard.pause(0); });
    resume->setVisible(false);
    QObject::connect(&manager.clipboard, &ClipboardService::pauseChanged, &tray, [=, &tray](bool paused) {
        resume->setVisible(paused);
        pause->menuAction()->setVisible(!paused);
        tray.setToolTip(paused ? tr("简一星环贴 · 已暂停收录") : tr("简一星环贴"));
        if (!paused) tray.showMessage(tr("简一星环贴"), tr("已恢复收录"));
    });
    trayMenu.addSeparator();
    auto *visible = trayMenu.addAction(tr("显示悬浮球"));
    visible->setCheckable(true);
    auto *settings = trayMenu.addAction(tr("偏好设置"));
    auto *guide = trayMenu.addAction(tr("使用指南"));
    trayMenu.addSeparator();
    auto *quit = trayMenu.addAction(tr("退出"));
    tray.setContextMenu(&trayMenu);
    tray.setToolTip(tr("简一星环贴"));
    auto syncBall = [&] { visible->setChecked(manager.config.get("showBall").toBool(true)); };
    syncBall();
    QObject::connect(&manager.config, &ConfigManager::changed, &trayMenu, syncBall);
    QObject::connect(visible, &QAction::triggered, &manager, &OrbitManager::ballVisibilityRequested);
    QObject::connect(&manager, &OrbitManager::resetBall, &ball, &BallWindow::resetPosition);
    QObject::connect(&ball, &BallWindow::quitRequested, &app, &QApplication::quit);
    QObject::connect(quit, &QAction::triggered, &app, &QApplication::quit);
    auto show = [&](int page) {
        menu.hide();
        ai.hide();
        window.showPage(page);
    };
    QObject::connect(&manager, &OrbitManager::manageRequested, &window, show);
    QObject::connect(manage, &QAction::triggered, &window, [&] { show(-1); });
    QObject::connect(settings, &QAction::triggered, &window, [&] { show(4); });
    QObject::connect(guide, &QAction::triggered, &window, [&] { show(-1); window.guide(); });
    QObject::connect(&instance, &SingleInstance::activationRequested, &window, [&] { show(-1); });
    QObject::connect(&tray, &QSystemTrayIcon::activated, &window, [&](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) show(-1);
    });
    auto open = [&](int zone, bool cursor) {
        if (QApplication::activeModalWidget()) return;
        auto &popup = zone == 2 ? ai : menu;
        if (popup.isVisible() && popup.zone() == zone) {
            popup.hide();
            return;
        }
        if (!popup.isVisible() || !popup.isActiveWindow()) desktop.rememberTarget();
        (zone == 2 ? menu : ai).hide();
        popup.openAt(zone, cursor || !ball.isVisible() ? QRect(QCursor::pos(), QSize(1, 1)) : ball.geometry());
    };
    QObject::connect(&menu, &QuickWindow::activeZone, &ball, &BallWindow::setActiveZone);
    QObject::connect(&ai, &QuickWindow::activeZone, &ball, &BallWindow::setActiveZone);
    QObject::connect(&ball, &BallWindow::openRequested, &app, [&](int zone) { open(zone, false); });
    QObject::connect(&manager, &OrbitManager::quickRequested, &app, [&](int zone) { open(zone, false); });
    QObject::connect(library, &QAction::triggered, &app, [&] { open(0, true); });
    QObject::connect(history, &QAction::triggered, &app, [&] { open(1, true); });
    QObject::connect(judge, &QAction::triggered, &app, [&] { open(2, false); });
    QObject::connect(&desktop, &Desktop::triggered, &app, [&](bool records) { open(records ? 1 : 0, true); });
    QObject::connect(&manager, &OrbitManager::pasteRequested, &desktop, &Desktop::paste);
    QObject::connect(&desktop, &Desktop::pasteFailed, &tray, [&] {
        tray.showMessage(tr("已复制"), tr("未能自动粘贴，请在目标窗口按 Ctrl+V。"));
    });
    QObject::connect(&desktop, &Desktop::clipboardReplaced, &tray, [&] {
        tray.showMessage(tr("简一星环贴"), tr("剪贴板内容已变更，已取消自动粘贴。"));
    });
    if (smoke) {
        window.showPage(0);
        menu.openAt(0, ball.geometry());
        if (manager.library.items().isEmpty() || !window.isVisible() || !ball.isVisible() || !menu.isVisible()) return 3;
        QTimer::singleShot(100, &app, [&] {
            menu.hide();
            ai.openAt(2, ball.geometry());
            QTimer::singleShot(120, &app, [&] { app.exit(ai.isVisible() && !menu.isVisible() ? 0 : 4); });
        });
        return app.exec();
    }
    const auto bind = [&] {
        return desktop.bind(manager.config.get("menuHotkey").toString("Alt+C"),
                            manager.config.get("historyHotkey").toString("Alt+V"));
    };
    QObject::connect(&manager, &OrbitManager::hotkeysRequested, &desktop, [&](const QString &a, const QString &b) {
        const auto failed = desktop.bind(a, b);
        if (!failed.isEmpty() || !manager.update({{"menuHotkey", a}, {"historyHotkey", b}})) {
            bind();
            emit manager.hotkeyStatus(tr("无法注册快捷键，已保留原设置。") + failed.join(", "));
        } else emit manager.hotkeyStatus(tr("快捷键已保存"));
    });
    const bool hasTray = QSystemTrayIcon::isSystemTrayAvailable();
    if (hasTray) tray.show();
    const auto failed = bind();
    if (!failed.isEmpty()) {
        const auto message = tr("快捷键不可用，请检查是否被其他程序占用。") + failed.join(", ");
        emit manager.hotkeyStatus(message);
        tray.showMessage(tr("简一星环贴"), message);
    }
    manager.clipboard.start();
    if (!hasTray || args.isSet("show") || (!args.isSet("background") && !manager.config.get("minimized").toBool()))
        window.show();
    const int result = app.exec();
    tray.hide();
    if (!manager.library.flush(error)) warn(error);
    if (!manager.clipboard.flush(error)) warn(error);
    return result;
}

} // namespace jy

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("JianYiOrbitPaste");
    app.setOrganizationName("JianYi");
    app.setApplicationVersion(JIANYI_APP_VERSION);
    app.setWindowIcon(QIcon(":/icons/orbit.png"));
    app.setQuitOnLastWindowClosed(false);
    return jy::start(app);
}
