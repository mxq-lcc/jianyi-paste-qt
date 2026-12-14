#include "managers/orbitmanager.h"
#include "managers/thememanager.h"
#include "platform/desktop.h"
#include "platform/singleinstance.h"
#include "utils/template.h"
#include "widgets/ballwindow.h"
#include "widgets/entrylist.h"
#include "widgets/mainwindow.h"
#include "widgets/pages/librarypage.h"
#include "widgets/quickwindow.h"
#include "widgets/workarea.h"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTabBar>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace jy;

class OrbitTests : public QObject {
    Q_OBJECT
    static void capture(QWidget &widget, const QString &name)
    {
        QTest::qWait(60);
        const auto folder = qEnvironmentVariable("ORBIT_CAPTURE_DIR");
        if (!folder.isEmpty())
            QVERIFY(widget.grab().save(QDir(folder).filePath(name + ".png")));
    }
private slots:
    void initTestCase()
    {
        qApp->setApplicationVersion(JIANYI_APP_VERSION);
        qApp->setWindowIcon(QIcon(":/icons/orbit.png"));
    }
    void templates()
    {
        const QString json = R"({"name":"Alice"})";
        QVERIFY(Template::fields(json).isEmpty());
        QCOMPARE(Template::expand(json, {}, {}), json);
        for (const QString code : {"function demo() { return true }", "if (ok) { run() }",
                                   "const fn = () => { value }", "try { work() } catch (e) { throw e }",
                                   "class Test { value }", "function now() {日期}"}) {
            QVERIFY2(Template::fields(code).isEmpty(), qPrintable(code));
            QCOMPARE(Template::expand(code, {{"value", "X"}, {"return true", "Y"}}, {}), code);
        }
        const QString mixed = "function f() {value}\n{value} · ｛Full Name｝";
        QCOMPARE(Template::fields(mixed), (QStringList{"value", "Full Name"}));
        QCOMPARE(Template::expand(mixed, {{"value", "42"}, {"Full Name", "小林"}}, {}),
                 "function f() {value}\n42 · 小林");
        const QString src = "｛姓名｝，{姓名}，{日期时间} {剪贴板} {时间}";
        QCOMPARE(Template::fields(src), QStringList{"姓名"});
        QCOMPARE(Template::expand(src, {{"姓名", "小林"}}, "{姓名}", QDateTime(QDate(2026, 1, 2), QTime(8, 9))),
                 QString("小林，小林，2026-01-02 08:09 {姓名} 08:09"));
    }

    void singleInstance()
    {
        const auto name = "orbit-test-" + Entry::newId();
        SingleInstance first(name), second(name);
        QVERIFY(first.tryLock());
        QVERIFY(!second.tryLock());
        QSignalSpy notify(&first, &SingleInstance::activationRequested);
        QVERIFY(second.requestActivation());
        QTRY_COMPARE(notify.count(), 1);
    }

    void hotkeys()
    {
#ifdef Q_OS_WIN
        Desktop desktop;
        const QString key = "Ctrl+Shift+Alt+F23";
        const auto once = desktop.bind(key, "");
        if (!once.isEmpty()) QSKIP("测试组合键在系统中不可用");
        QVERIFY(!desktop.bind("A", "").isEmpty());
        QVERIFY(desktop.bind(key, "Ctrl+Shift+Alt+F24").isEmpty());
        QVERIFY(desktop.bind({}, {}).isEmpty());
#endif
    }

    void library()
    {
        QTemporaryDir dir;
        QString error;
        LibraryService service(dir.filePath("snippets.json"));
        QVERIFY2(service.load(error), qPrintable(error));
        const auto initial = service.items();
        QVERIFY(!initial.isEmpty());
        QCOMPARE(service.merge(initial, error), 0);
        auto item = Entry::read({{"name", "手机号"}, {"category", "全部"}, {"content", "号码"}});
        QVERIFY(service.save(item, error));
        QCOMPARE(service.items().first().category, "常用");
        QCOMPARE(LibraryService::filter(service.items(), "sjh", "常用").first().id, item.id);
        QVERIFY(service.increment(item.id, error));
        item = service.items().first();
        item.content = "已修改";
        QVERIFY(service.save(item, error));
        QVERIFY(service.load(error));
        QCOMPARE(service.items().first().count, 1);
        QCOMPARE(service.items().first().content, "已修改");
        QCOMPARE(service.items().size(), initial.size() + 1);
        QVERIFY(service.move(initial.last().id, item.id, error));
        QCOMPARE(service.items().first().id, initial.last().id);
        QVERIFY(service.remove(item.id, error));
        QCOMPARE(service.items().size(), initial.size());
        const auto old = service.items();
        QVERIFY(ConfigManager::write(dir.filePath("snippets.json"), "broken", error));
        QVERIFY(!service.load(error));
        QVERIFY(!service.remove(old.first().id, error));
        QCOMPARE(service.items().size(), old.size());
        QCOMPARE(ConfigManager::read(dir.filePath("snippets.json"), error), QByteArray("broken"));
        LibraryService impossible(dir.filePath("missing/snippets.json"));
        QVERIFY(!impossible.save(item, error));
        QVERIFY(impossible.items().isEmpty());
    }

    void location()
    {
        QTemporaryDir local, cloud;
        OrbitManager manager(local.path());
        QString error;
        QVERIFY(manager.load(error));
        const auto size = manager.library.items().size();
        QVERIFY(manager.selectLibraryDirectory(cloud.path()));
        QVERIFY(manager.remove(manager.library.items().first().id, false));
        OrbitManager reopened(local.path());
        QVERIFY(reopened.load(error));
        QCOMPARE(reopened.library.items().size(), size - 1);
        QVERIFY(reopened.selectLibraryDirectory({}));
        QCOMPARE(reopened.library.items().size(), size);
        QVERIFY(ConfigManager::write(cloud.filePath("orbit-snippets.json"), "broken", error));
        QVERIFY(!reopened.selectLibraryDirectory(cloud.path()));
        QCOMPARE(reopened.library.items().size(), size);
        QCOMPARE(reopened.config.get("libraryDirectory").toString(), QString{});
    }

    void damagedImageBackup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString error;
        const auto good = Entry::read({{"content", "正常文本"}});
        const auto bad = Entry::read({{"name", "坏图"}, {"content", "备注"}, {"image", "data:image/png;base64,AAAA"}});
        const Entries mixed{good, bad};
        const auto local = dir.filePath("snippets.json");
        const auto exportPath = dir.filePath("backup.json");
        const auto bytes = LibraryService::serialize(mixed);
        QVERIFY(ConfigManager::write(local, bytes, error));
        LibraryService library(local);
        QVERIFY(library.load(error));
        QCOMPARE(library.items().size(), 2);
        QVERIFY(ExchangeService::exportFile({good}, exportPath, error));
        const auto original = ConfigManager::read(exportPath, error);
        QVERIFY(!ExchangeService::exportFile(library.items(), exportPath, error));
        QVERIFY(error.contains("2") && error.contains("坏图"));
        QCOMPARE(ConfigManager::read(exportPath, error), original);
        QString backup;
        QVERIFY(!library.restore({good}, backup, error));
        QVERIFY(backup.isEmpty());
        QCOMPARE(library.items().size(), 2);
        QCOMPARE(ConfigManager::read(local, error), bytes);
        QVERIFY(QDir(dir.path()).entryList({"*-before-restore.json"}, QDir::Files).isEmpty());

        // 旧版已导出的损坏备份只能显式提取可用项，禁止部分覆盖当前库。
        QVERIFY(ConfigManager::write(exportPath, LibraryService::serialize(mixed, true), error));
        QList<int> skipped;
        QVERIFY(ExchangeService::importFile(exportPath, error, true, &skipped).isEmpty());
        QVERIFY(!error.isEmpty() && skipped.isEmpty());
        QVERIFY(ExchangeService::importFile(exportPath, error).isEmpty());
        const auto valid = ExchangeService::importFile(exportPath, error, false, &skipped);
        QVERIFY(error.isEmpty());
        QCOMPARE(skipped, QList<int>{2});
        QCOMPARE(valid.size(), 1);
        QCOMPARE(valid.first().json(), good.json());
        QCOMPARE(library.items().size(), 2);

        auto repaired = bad;
        repaired.image = ClipboardService::encode(QImage(":/icons/orbit.png"));
        QVERIFY(!repaired.image.isEmpty());
        QVERIFY(library.save(repaired, error));
        QVERIFY2(library.restore(valid, backup, error), qPrintable(error));
        const auto undo = ExchangeService::importFile(backup, error, true);
        QCOMPARE(undo.size(), 2);
        QCOMPARE(undo.first().image, repaired.image);
        QCOMPARE(undo.last().content, good.content);
        QCOMPARE(library.items().size(), 1);
    }

    void largeBackup()
    {
        QTemporaryDir dir;
        QString error;
        Entries rows;
        for (int i = 0; i < 5001; ++i) rows << Entry::read({{"content", QString::number(i)}});
        rows.first().count = 65;
        rows.first().order = 4;
        rows.first().literal = true;
        const auto file = dir.filePath("backup.json");
        QVERIFY(ExchangeService::exportFile(rows, file, error));
        const auto back = ExchangeService::importFile(file, error, true);
        QCOMPARE(back.size(), 5001);
        QCOMPARE(ExchangeService::importFile(file, error).size(), 5001);
        LibraryService lib(dir.filePath("local.json"));
        QVERIFY(lib.load(error));
        const auto original = lib.items().size();
        QString before;
        QVERIFY(lib.restore(back, before, error));
        QVERIFY(lib.load(error));
        QCOMPARE(lib.items().first().json(), rows.first().json());
        QCOMPARE(ExchangeService::importFile(before, error, true).size(), original);
        QVERIFY(ConfigManager::write(file, R"([{"image":"data:image/png;base64,AAAA"}])", error));
        QVERIFY(ExchangeService::importFile(file, error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void exchange()
    {
        QJsonObject release{{"tag_name", "v1.0.0"}, {"assets", QJsonArray{QJsonObject{{"name", "floatingball.exe"}}}}};
        QVERIFY(!ExchangeService::newerQtPackage(release, "0.9.5"));
        release["assets"] = QJsonArray{QJsonObject{{"name", "JianYiOrbitPaste-1.0.0-windows-x64.zip"}}};
        QVERIFY(ExchangeService::newerQtPackage(release, "0.9.5"));
        QVERIFY(!ExchangeService::newerQtPackage(release, "1.0.0"));
        QTemporaryDir dir;
        QString error;
        Entries entries{
            Entry::read({{"name", "段落"}, {"category", "示例"}, {"content", "=1+2"}}),
            Entry::read({{"name", "含换行"}, {"category", "示例"}, {"content", "第一行\n第二行"}})};
        for (const QString &ext : {"xlsx", "json"}) {
            const auto path = dir.filePath("items." + ext);
            QVERIFY2(ExchangeService::exportFile(entries, path, error), qPrintable(error));
            const auto back = ExchangeService::importFile(path, error);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QCOMPARE(back.size(), 2);
            QCOMPARE(back[0].content, entries[0].content);
            QCOMPARE(back[1].content, entries[1].content);
            QCOMPARE(back[1].category, entries[1].category);
        }
        const auto csv = dir.filePath("import.csv");
        QVERIFY(ConfigManager::write(csv,"Name,Text\r\none,\"a,b\n\"\"c\"\"\"\r\n",error));
        auto result = ExchangeService::importFile(csv, error);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.first().content, "a,b\n\"c\"");
        const auto yml = dir.filePath("import.yml");
        QVERIFY(ConfigManager::write(yml, "matches:\n  - trigger: ':hi'\n    replace: hello", error));
        result = ExchangeService::importFile(yml, error);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.first().name, ":hi");

        // 常规构建完全离线测试，显式设置环境变量才访问仓库公开接口。
        if (qEnvironmentVariableIntValue("ORBIT_TEST_GITHUB") == 1) {
            ExchangeService exchange;
            int count = -1;
            QString message;
            connect(&exchange, &ExchangeService::received, this, [&](const Entries &remote, const QString &failure) {
                count = int(remote.size());
                message = failure;
            });
            exchange.fetchPresets();
            QTRY_VERIFY_WITH_TIMEOUT(count >= 0, 18000);
            QVERIFY2(count > 0, qPrintable(message));
            QSignalSpy checked(&exchange, &ExchangeService::releaseChecked);
            exchange.checkRelease();
            QVERIFY(checked.wait(18000));
            QVERIFY(!checked.first().first().toString().contains("无法"));
        }
    }

    void clipboard()
    {
        QMimeData text;
        text.setText("第一条");
        QVERIFY(!ClipboardService::fromMime(&text, {{"recordText", false}}).hasData());
        const auto original = ClipboardService::fromMime(&text, {});
        auto history = ClipboardService::append({}, original, {});
        history = ClipboardService::append(history, original, {});
        QCOMPARE(history.size(), 1);
        QCOMPARE(history.first().count, 2);
        history.first().pinned = true;
        for (int i = 0; i < 12; ++i) {
            text.setText(QString::number(i));
            history = ClipboardService::append(history, ClipboardService::fromMime(&text, {}), {{"textMax", 10}});
        }
        QCOMPARE(history.size(), 11);
        QVERIFY(LibraryService::filter(history, {}, {}, false, true).first().pinned);
        text.setData("application/x-jianyi-orbit", "1");
        QVERIFY(!ClipboardService::fromMime(&text, {}).hasData());
        QMimeData files;
        files.setUrls({QUrl::fromLocalFile("D:/a.txt")});
        QCOMPARE(ClipboardService::fromMime(&files, {}).kind(), "files");
        QVERIFY(!ClipboardService::fromMime(&files, {{"recordFiles", false}}).hasData());
        QMimeData image;
        QImage img(32, 36, QImage::Format_RGB32);
        img.fill(Qt::blue);
        image.setImageData(img);
        const auto entry = ClipboardService::fromMime(&image, {});
        QCOMPARE(entry.kind(), "image");
        QCOMPARE(ClipboardService::decode(entry.image).size(), img.size());
    }

    void clipboardPersistence()
    {
        if (qApp->platformName() != "offscreen") QSKIP("仅使用隔离剪贴板");
        QTemporaryDir dir;
        ConfigManager config(dir.path());
        QString error;
        QVERIFY(config.load(error));
        ClipboardService clips(&config);
        clips.start();
        QApplication::clipboard()->setText("隔离测试数据");
        QTRY_COMPARE(clips.items().size(), 1);
        QVERIFY(clips.pin(clips.items().first().id, error));
        QVERIFY(clips.put(clips.items().first(), error));
        QCOMPARE(clips.items().first().count, 1);
#ifdef Q_OS_WIN
        const auto encrypted = ConfigManager::read(dir.filePath("history.db"), error);
        QVERIFY(!encrypted.isEmpty());
        QVERIFY(!encrypted.contains("隔离测试数据"));
        ClipboardService reopened(&config);
        QVERIFY(reopened.load(error));
        QCOMPARE(reopened.items().size(), 1);
        QVERIFY(reopened.items().first().pinned);
        auto record = reopened.items().first();
        QVERIFY(reopened.resolve(record, error));
        QCOMPARE(record.content, "隔离测试数据");
#endif
        QVERIFY(clips.clear(error));
        QVERIFY(clips.items().isEmpty());
        QImage img(8, 12, QImage::Format_RGB32);
        img.fill(Qt::red);
        QApplication::clipboard()->setImage(img);
        QTRY_COMPARE(clips.items().size(), 1);
        QVERIFY(clips.put(clips.items().first(), error));
        QCOMPARE(QApplication::clipboard()->image().size(), img.size());
        const auto file = dir.filePath("sample.txt");
        QVERIFY(ConfigManager::write(file, "sample", error));
        auto *data = new QMimeData;
        data->setUrls({QUrl::fromLocalFile(file)});
        QApplication::clipboard()->setMimeData(data);
        QTRY_COMPARE(clips.items().size(), 2);
        QVERIFY(clips.put(clips.items().first(), error));
        QCOMPARE(QApplication::clipboard()->mimeData()->urls().first().toLocalFile(), file);
        Entry missing;
        missing.files << dir.filePath("missing");
        QVERIFY(!clips.put(missing, error));
    }

    void zones()
    {
        QCOMPARE(BallWindow::zoneAt({50, 50}, 100), 0);
        QCOMPARE(BallWindow::zoneAt({50, 10}, 100), 0);
        QCOMPARE(BallWindow::zoneAt({85, 75}, 100), 1);
        QCOMPARE(BallWindow::zoneAt({15, 75}, 100), 2);
        const QRect display(-1280, 40, 1280, 680);
        for (const auto pt : {display.topLeft(), display.bottomRight(), display.center()}) {
            const QSize size(790, 552);
            const auto p = QuickWindow::position(QRect(pt, QSize(1, 1)), size, display);
            QVERIFY(display.contains(QRect(p, size)));
        }
    }

    void workArea()
    {
        const QRect side(-853, -120, 853, 459);
        for (const auto pos : {side.topLeft(), side.bottomRight(), QPoint(10, 500), QPoint(-1000, -200)}) {
            for (const auto size : {QSize(128, 128), QSize(829, 435)})
                QVERIFY(side.contains(QRect(ui::boundedPosition(side, size, pos), size)));
        }
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        auto *screen = QApplication::primaryScreen();
        const auto area = screen->availableGeometry();
        QVERIFY(manager.update({{"ballX", area.right() - 31}, {"ballY", area.bottom() - 31},
                                {"ballSize", 56}, {"showBall", false}}));
        BallWindow ball(&manager);
        QVERIFY(area.contains(ball.geometry()));
        QVERIFY(manager.update({{"ballSize", 128}}));
        QVERIFY(area.contains(ball.geometry()));
        ThemeManager theme(&manager.config);
        MainWindow window(&manager, &theme);
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        const QRect small(area.topLeft(), QSize(853, 459).boundedTo(area.size()));
        emit screen->availableGeometryChanged(small);
        QVERIFY(small.contains(window.geometry()));
        QVERIFY(window.minimumWidth() <= small.width() && window.minimumHeight() <= small.height());
        emit screen->availableGeometryChanged(area);
        QCOMPARE(window.minimumSize(), QSize(930, 560).boundedTo(area.size() - QSize(24, 24)));
    }

    void model()
    {
        QVERIFY(ModelService::endpoint("http://localhost.example/v1").isEmpty());
        QVERIFY(ModelService::endpoint("https://user@example.org").isEmpty());
        QCOMPARE(ModelService::endpoint("http://127.0.0.1:9020/v1/").path(), "/v1/chat/completions");
        QCOMPARE(ModelService::endpoint("https://open.bigmodel.cn/api/v1").path(), "/api/v1/responses");
        QCOMPARE(ModelService::directions("请参考\n" R"({"directions":[{"label":"回复"},{"label":"回复"}]})"), QStringList{"回复"});
        QCOMPARE(ModelService::directions("- 【改写】\n- 总结").size(), 2);
        QCOMPARE(ModelService::response({{"output_text", "正文"}}), "正文");
    }

    void modelWorkflow();
    void windows();
    void renderWindows();
};

void OrbitTests::modelWorkflow()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int calls = 0;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *peer = server.nextPendingConnection();
        connect(peer, &QTcpSocket::readyRead, peer, [peer, &calls] {
            const auto request = peer->peek(peer->bytesAvailable());
            const auto separator = request.indexOf("\r\n\r\n");
            if (separator < 0) return;
            const auto json = QJsonDocument::fromJson(request.mid(separator + 4));
            if (json.isNull()) return;
            peer->readAll();
            const auto input = json.object()["messages"].toArray().last().toObject()["content"].toString();
            if (!input.contains("会议纪要")) return;
            const auto response = calls++ == 0 ? QString(R"({"labels":["正式回复","提取要点","精简"]})")
                : input.contains("正式回复") ? QString("已收到会议纪要。") : QString{};
            const auto bytes = QJsonDocument(QJsonObject{{"output_text", response}}).toJson();
            peer->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                        + QByteArray::number(bytes.size()) + "\r\n\r\n" + bytes);
            peer->disconnectFromHost();
        });
    });
    QTemporaryDir dir;
    OrbitManager manager(dir.path());
    QString error;
    QVERIFY(manager.load(error));
    const auto endpoint = QString("http://127.0.0.1:%1/v1").arg(server.serverPort());
    QVERIFY(manager.saveModel({endpoint, "local", "test-placeholder", 5, true}));
    ThemeManager theme(&manager.config);
    QVERIFY(!ConfigManager::read(dir.filePath("settings.json"), error).contains("test-placeholder"));
    QuickWindow ai(&manager, true);
    ai.setAttribute(Qt::WA_DontShowOnScreen);
    ai.openAt(2, {0, 0, 40, 40});
    auto *input = ai.findChild<QPlainTextEdit *>("aiInput");
    auto *result = ai.findChild<QPlainTextEdit *>("aiResult");
    auto *analyze = ai.findChild<QPushButton *>("analyze");
    QVERIFY(input && result && analyze);
    input->setPlainText("会议纪要已发送，请查收。");
    QTest::mouseClick(analyze, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!input->isReadOnly(), 3500);
    QPushButton *choice = nullptr;
    for (auto *b : ai.findChildren<QPushButton *>())
        if (b->accessibleName() == "正式回复") choice = b;
    QVERIFY(choice);
    QTest::mouseClick(choice, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(result->toPlainText(), QString("已收到会议纪要。"), 3500);
    QCOMPARE(calls, 2);
    ai.hide();
    ai.openAt(2, {0, 0, 40, 40});
    QCOMPARE(result->toPlainText(), "已收到会议纪要。");
    if (qApp->platformName() == "offscreen") {
        auto *copy = ai.findChild<QPushButton *>("copyResult");
        QVERIFY(copy && copy->isEnabled());
        QSignalSpy paste(&manager, &OrbitManager::pasteRequested);
        QTest::mouseClick(copy, Qt::LeftButton);
        QCOMPARE(QApplication::clipboard()->text(), result->toPlainText());
        QCOMPARE(paste.count(), 0);
    }
    capture(ai, "ai");
    input->insertPlainText("修改");
    QVERIFY(result->toPlainText().isEmpty());
}

void OrbitTests::windows()
{
    if (qApp->platformName() != "offscreen") QSKIP("只在离屏环境执行复制操作");
    QTemporaryDir dir;
    OrbitManager manager(dir.path());
    QString error;
    QVERIFY(manager.load(error));
    ThemeManager theme(&manager.config);
    MainWindow main(&manager, &theme);
    main.resize(1180, 774);
    auto *nav = main.findChild<QListWidget *>("sideNav");
    auto *stack = main.findChild<QStackedWidget *>("pages");
    QVERIFY(nav && stack);
    QCOMPARE(nav->count(), 6);
    for (int page = 0; page < 6; ++page) {
        main.showPage(page);
        QCOMPARE(stack->currentIndex(), page);
        capture(main, QString("page%1").arg(page));
    }
    main.showPage(0);
    auto *create = main.findChild<QPushButton *>("newEntry");
    QVERIFY(create);
    QTimer::singleShot(100, this, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit *>("entryName")->setText("测试字段");
        dialog->findChild<QPlainTextEdit *>("entryContent")->setPlainText("你好，{姓名}");
        dialog->findChild<QPushButton *>("saveEntry")->click();
    });
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(manager.library.items().first().name, "测试字段");
    main.resize(946, 570);
    manager.update({{"theme", "dark"}});
    QVERIFY(ThemeManager::dark());
    capture(main, "small");
    BallWindow ball(&manager);
    QSignalSpy opened(&ball, &BallWindow::openRequested);
    QTest::mouseClick(&ball, Qt::LeftButton, {}, QPoint(28, 9));
    QCOMPARE(opened.count(), 1);
    QCOMPARE(opened.first().first().toInt(), 0);
    capture(ball, "ball");
    QuickWindow menu(&manager, false);
    menu.openAt(0, ball.geometry());
    capture(menu, "quick");
    auto *pages = menu.findChild<QStackedWidget *>();
    QVERIFY(pages);
    auto *search = pages->currentWidget()->findChild<QLineEdit *>("search");
    QVERIFY(search);
    search->setText("测试字段");
    QTest::keyClick(search, Qt::Key_Tab, Qt::ControlModifier);
    QTRY_COMPARE(menu.zone(), 1);
    QTest::keyClick(&menu, Qt::Key_Tab, Qt::ControlModifier);
    QTRY_COMPARE(menu.zone(), 0);
    QTimer::singleShot(100, this, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit *>()->setText("小林");
        dialog->accept();
    });
    QTest::keyClick(search, Qt::Key_Return);
    QCOMPARE(QApplication::clipboard()->text(), "你好，小林");
    QVERIFY(!menu.isVisible());
    QCOMPARE(manager.library.items().first().count, 1);
    menu.openAt(1, ball.geometry());
    QTest::keyClick(&menu, Qt::Key_Escape);
    QTRY_VERIFY(!menu.isVisible());
    menu.openAt(0, ball.geometry());
    search->setText("同意开干");
    auto *grid = pages->currentWidget()->findChild<EntryList *>();
    QVERIFY(grid && grid->count() > 0);
    const QString value = grid->current().content;
    QTest::qWait(60);
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualRect(grid->model()->index(0, 0)).center());
    QTRY_VERIFY(!menu.isVisible());
    QCOMPARE(QApplication::clipboard()->text(), value);
}

void OrbitTests::renderWindows()
{
    if (qEnvironmentVariableIsEmpty("ORBIT_CAPTURE_DIR")) return;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    OrbitManager manager(dir.path());
    QString error;
    QVERIFY(manager.load(error));
#ifdef Q_OS_WIN
    // 用示例内容生成文档截图，避免读取当前桌面的剪贴板。
    Entries examples;
    for (const QString &text : {"谢谢反馈，已收到。我会在今天下午三点前回复。", "下周例会改到周三上午 10 点，地点不变。",
                                "请把这份会议纪要整理成待办清单，保留负责人和截止时间。", "https://github.com/mxq-lcc/jianyi-paste-qt",
                                "辛苦啦，文档已经更新到共享目录。", "会议主题  ·  产品体验回访"}) {
        Entry e;
        e.content = text;
        examples << e;
    }
    Entry image, file;
    image.image = ClipboardService::encode(QImage(":/icons/orbit.png"));
    file.files = {"D:/示例/周会纪要.docx", "D:/示例/项目排期.xlsx"};
    examples.insert(2, file);
    examples.insert(4, image);
    for (int i = 1; i <= 54; ++i) {
        Entry entry;
        entry.content = QString("项目例会记录 %1").arg(i);
        examples.append(entry);
    }
    QJsonArray history;
    for (int i = 0; i < examples.size(); ++i) {
        auto &item = examples[i];
        item.id = Entry::newId();
        item.created = item.updated = QDateTime(QDate(2026, 12, 10), QTime(14, 38))
            .addSecs(-i * 360).toUTC().toString(Qt::ISODateWithMs);
        item.pinned = (i == 0);
        item.count = i == 0 ? 6 : i == 3 ? 3 : 1;
        history.append(item.json(true));
    }
    const auto bytes = Desktop::protect(QJsonDocument(history).toJson(), false, error);
    QVERIFY(error.isEmpty());
    QVERIFY(ConfigManager::write(dir.filePath("history.dat"), bytes, error));
    QVERIFY(manager.clipboard.load(error));
#endif
    ThemeManager theme(&manager.config);
    MainWindow main(&manager, &theme);
    main.setAttribute(Qt::WA_DontShowOnScreen);
    main.resize(1180, 774);
    for (int page = 0; page < 6; ++page) {
        main.showPage(page);
        capture(main, QString("page%1").arg(page));
        if (page == 4) {
            auto *view = main.findChild<QStackedWidget *>("pages")->currentWidget()->findChild<QScrollArea *>();
            if (view) {
                view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
                capture(main, "retention");
            }
        }
    }
    main.showPage(0);
    main.resize(946, 570);
    manager.update({{"theme", "dark"}});
    capture(main, "small");
    auto *grid = main.findChild<QStackedWidget *>("pages")->currentWidget()->findChild<EntryList *>();
    QVERIFY(grid);
    QCOMPARE(grid->visualRect(grid->model()->index(0, 0)).top(),
             grid->visualRect(grid->model()->index(grid->columns()-1, 0)).top());
    QuickWindow quick(&manager, false);
    quick.setAttribute(Qt::WA_DontShowOnScreen);
    quick.openAt(0, {0, 0, 40, 40});
    capture(quick, "quick");
}

QTEST_MAIN(OrbitTests)
#include "tst_orbit.moc"
