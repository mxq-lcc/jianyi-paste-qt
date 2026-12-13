#include "managers/orbitmanager.h"
#include "managers/thememanager.h"
#include "widgets/entrylist.h"
#include "widgets/pages/librarypage.h"
#include "widgets/quickwindow.h"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QFile>
#include <QLineEdit>
#include <QMimeData>
#include <QSemaphore>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace jy;

class CopyTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(qApp->platformName() == "offscreen", "只允许在隔离剪贴板中运行");
        qApp->setQuitOnLastWindowClosed(false);
    }

    void formatsAndPrivacy()
    {
        QMimeData data;
        data.setText(QString(99999, 'a') + "🌌");
        const auto truncated = ClipboardService::fromMime(&data, {});
        QCOMPARE(truncated.content.size(), 99999);
        QVERIFY(truncated.content.isValidUtf16());
        data.setText(QString(99998, 'a') + "🌌");
        QCOMPARE(ClipboardService::fromMime(&data, {}).content, data.text());
        const QString include = "application/x-qt-windows-mime;value=\"CanIncludeInClipboardHistory\"";
        data.setData(include, QByteArray(4, '\0'));
        QVERIFY(!ClipboardService::fromMime(&data, {}).hasData());
        data.setData(include, QByteArray::fromHex("01000000"));
        QCOMPARE(ClipboardService::fromMime(&data, {}).content, data.text());
        data.removeFormat(include);
        for (const QString &format : {"application/x-jianyi-orbit", "Clipboard Viewer Ignore",
                                      "application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\"",
                                      "application/x-qt-windows-mime;value=\"Clipboard Viewer Ignore\""}) {
            data.setData(format, "1");
            QVERIFY(!ClipboardService::fromMime(&data, {}).hasData());
            data.removeFormat(format);
        }
        data.setUrls({QUrl::fromLocalFile("D:/test.txt")});
        QVERIFY(!ClipboardService::fromMime(&data, {{"recordFiles", false}}).hasData());
        data.clear();
        QImage image(13, 17, QImage::Format_ARGB32);
        image.fill(QColor("#8888ccdd"));
        data.setImageData(image);
        data.setText("辅助说明");
        QVERIFY(!ClipboardService::fromMime(&data, {{"recordImage", false}}).hasData());
        const auto captured = ClipboardService::fromMime(&data, {});
        QCOMPARE(ClipboardService::decode(captured.image), image);
    }

    void templateAndFailure()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        const auto snippet = Entry::read({{"name", "模板"}, {"content", "｛姓名｝\n{剪贴板} / {姓名}"}});
        QVERIFY(manager.save(snippet));
        auto *clip = QApplication::clipboard();
        clip->setText("原文{姓名}");
        manager.clipboard.start();
        QVERIFY(manager.copy(snippet, {{"姓名", "🌌{时间}"}}, true));
        QCOMPARE(clip->text(), "🌌{时间}\n原文{姓名} / 🌌{时间}");
        QCOMPARE(manager.library.items().first().count, 1);
        QVERIFY(manager.clipboard.items().isEmpty());
        QSignalSpy success(&manager, &OrbitManager::copied);
        QSignalSpy failure(&manager, &OrbitManager::failed);
        const auto previous = clip->text();
        auto bad = snippet;
        bad.content = " \r\n";
        QVERIFY(!manager.copy(bad, {}, true));
        bad.image = "data:image/png;base64,broken";
        QVERIFY(!manager.copy(bad, {}, true));
        bad.image.clear();
        bad.files = {manager.library.file(), dir.filePath("missing")};
        QVERIFY(!manager.copy(bad, {}, true));
        QCOMPARE(clip->text(), previous);

        // 在写入和确认之间，把剪贴板替换为携带上次标记的内容。
        const QString format = "application/x-jianyi-orbit";
        const auto oldToken = clip->mimeData()->data(format);
        QVERIFY(!oldToken.isEmpty());
        connect(clip, &QClipboard::dataChanged, this, [=] {
            auto *other = new QMimeData;
            other->setText("旧副本");
            other->setData(format, oldToken);
            clip->setMimeData(other);
        }, Qt::SingleShotConnection);
        QVERIFY(!manager.copy(snippet, {{"姓名", "第二次"}}, true));
        QCOMPARE(clip->text(), "旧副本");
        QCOMPARE(failure.count(), 4);
        QCOMPARE(success.count(), 0);
        QVERIFY(manager.library.load(error));
        QCOMPARE(manager.library.items().first().count, 1);
        QVERIFY(manager.clipboard.items().isEmpty());
    }

    void burstAndReopen()
    {
        QTemporaryDir dir;
        QString error;
        const auto item = Entry::read({{"name", "压力测试"}, {"content", "{序号}"}});
        {
            OrbitManager manager(dir.path());
            QVERIFY(manager.load(error));
            QVERIFY(manager.update({{"textMax", 500}}));
            QVERIFY(manager.save(item));
            manager.clipboard.start();
            manager.clipboard.start();
            auto *clip = QApplication::clipboard();
            for (int i = 0; i < 1000; ++i) {
                const QString value = QString::number(i);
                clip->setText("外部 " + value);
                QVERIFY(manager.copy(item, {{"序号", value}}, true));
                QCOMPARE(clip->text(), value);
                if (i % 50 == 0) QCoreApplication::processEvents();
            }
            QCOMPARE(manager.library.items().first().count, 1000);
            QCOMPARE(manager.clipboard.items().size(), 500);
            for (int i = 0; i < 500; ++i) {
                const auto &e = manager.clipboard.items().at(i);
                QCOMPARE(e.content, QString("外部 %1").arg(999 - i));
                QCOMPARE(e.count, 1);
            }
            QVERIFY(manager.update({{"recordText", false}}));
            clip->setText("不应记录");
            // 有待写内容时立即析构，模拟快速退出。
        }
        OrbitManager reopened(dir.path());
        QVERIFY(reopened.load(error));
        QCOMPARE(reopened.library.items().first().count, 1000);
#ifdef Q_OS_WIN
        QCOMPARE(reopened.clipboard.items().size(), 500);
        QCOMPARE(reopened.clipboard.items().first().content, "外部 999");
        QCOMPARE(reopened.clipboard.items().last().content, "外部 500");
        const auto encrypted = ConfigManager::read(dir.filePath("history.dat"), error);
        QVERIFY(!encrypted.isEmpty() && !encrypted.contains("外部 999"));
#endif
    }

    void immediateHistoryActions()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        manager.clipboard.start();
        auto *clip = QApplication::clipboard();
        clip->setText("保留");
        QVERIFY(!manager.clipboard.items().isEmpty());
        const auto id = manager.clipboard.items().first().id;
        QVERIFY(manager.pin(id));
        clip->setText("重复");
        clip->setText("保留");
        QCOMPARE(manager.clipboard.items().first().id, id);
        QVERIFY(manager.clipboard.items().first().pinned);
        QCOMPARE(manager.clipboard.items().first().count, 2);
        QVERIFY(manager.remove(manager.clipboard.items().last().id, true));
        QVERIFY(manager.clipboard.load(error));
        QCOMPARE(manager.clipboard.items().size(), 1);
        QCOMPARE(manager.clipboard.items().first().count, 2);
        clip->setText("立即清空");
        QVERIFY(manager.clearHistory());
        QTest::qWait(160);
        QVERIFY(manager.clipboard.load(error));
        QVERIFY(manager.clipboard.items().isEmpty());
    }

    void conflictAndSwitch()
    {
        QTemporaryDir local, other;
        OrbitManager manager(local.path());
        QString error;
        QVERIFY(manager.load(error));
        auto original = manager.library.items().first();
        const auto file = manager.library.file();
        const auto bytes = ConfigManager::read(file, error);
        QSignalSpy failed(&manager, &OrbitManager::failed);
        QVERIFY(manager.library.increment(original.id, error));
        QVERIFY(ConfigManager::write(file, "[]", error));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 3000);
        QVERIFY(!manager.selectLibraryDirectory(other.path()));
        QCOMPARE(manager.library.file(), file);
        QCOMPARE(ConfigManager::read(file, error), "[]");
        QVERIFY(ConfigManager::write(file, bytes, error));
        QVERIFY(manager.selectLibraryDirectory(other.path()));
        QCOMPARE(manager.library.items().first().count, original.count + 1);
        QVERIFY(manager.library.increment(original.id, error));
        original.content = "编辑旧副本";
        QVERIFY(manager.save(original));
        QCOMPARE(manager.library.items().first().count, original.count + 2);
        QVERIFY(manager.selectLibraryDirectory({}));
        QCOMPARE(manager.library.items().first().count, original.count + 1);
        QVERIFY(manager.selectLibraryDirectory(other.path()));
        QCOMPARE(manager.library.items().first().count, original.count + 2);
    }

#ifdef Q_OS_WIN
    void protectedHistory()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        manager.clipboard.start();
        QSignalSpy failed(&manager, &OrbitManager::failed);
        const auto file = dir.filePath("history.dat");
        // 用同名文件夹模拟不可写，恢复路径后重试同一快照。
        QVERIFY(QDir(dir.path()).mkdir("history.dat"));
        QApplication::clipboard()->setText("等待存储");
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 3000);
        QVERIFY(!manager.clipboard.load(error));
        QCOMPARE(manager.clipboard.items().first().content, "等待存储");
        QVERIFY(QDir(dir.path()).rename("history.dat", "busy"));
        QVERIFY(manager.clipboard.load(error));
        QCOMPARE(manager.clipboard.items().first().content, "等待存储");

        QVERIFY(ConfigManager::write(file, "damaged", error));
        QVERIFY(!manager.clipboard.load(error));
        QApplication::clipboard()->setText("不覆盖损坏文件");
        QVERIFY(!manager.clearHistory());
        QTest::qWait(150);
        QCOMPARE(ConfigManager::read(file, error), "damaged");
    }
#endif

    void coalescingWhileBusy()
    {
        static QSemaphore entered, resume;
        static QList<int> writes;
        writes.clear();
        Entries items{Entry{}};
        SnapshotWriter writer(items, {}, [](const QString &, const Entries &snapshot, const QByteArray &) {
            if (snapshot.first().count == 1) {
                entered.release();
                resume.tryAcquire(1, 3000);
            }
            writes << snapshot.first().count;
            return SnapshotWriter::Result{};
        });
        items.first().count = 1;
        writer.schedule();
        QTRY_VERIFY_WITH_TIMEOUT(entered.available(), 1500);
        entered.acquire();
        for (int i = 2; i <= 100; ++i) {
            items.first().count = i;
            writer.schedule();
        }
        QTest::qWait(120);
        resume.release();
        QString error;
        QVERIFY(writer.flush(error));
        QCOMPARE(writes, QList<int>({1, 100}));
        QTest::qWait(100);
        QCOMPARE(writes.size(), 2);
    }

    void menuCancelAndRetry()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        const auto item = Entry::read({{"name", "取消模板"}, {"content", "用户 {名称}"}});
        QVERIFY(manager.save(item));
        ThemeManager theme(&manager.config);
        QuickWindow menu(&manager, false);
        menu.openAt(0, {0, 0, 40, 40});
        auto *stack = menu.findChild<QStackedWidget *>();
        QVERIFY(stack);
        auto *search = stack->currentWidget()->findChild<QLineEdit *>("search");
        QVERIFY(search);
        search->setText(item.name);
        QSignalSpy paste(&manager, &OrbitManager::pasteRequested);
        auto *clip = QApplication::clipboard();
        clip->setText("原有内容");
        QTimer::singleShot(20, this, [] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) dialog->reject();
        });
        QTest::keyClick(search, Qt::Key_Return);
        QVERIFY(menu.isVisible());
        QCOMPARE(clip->text(), "原有内容");
        QCOMPARE(manager.library.items().first().count, 0);
        QCOMPARE(paste.count(), 0);
        auto updated = item;
        updated.image = "data:image/png;base64,broken";
        QVERIFY(manager.save(updated));
        QTest::keyClick(search, Qt::Key_Return);
        QVERIFY(menu.isVisible());
        QCOMPARE(paste.count(), 0);
        QCOMPARE(manager.library.items().first().count, 0);
        updated.image.clear();
        updated.content = "成功";
        QVERIFY(manager.save(updated));
        QTest::keyClick(search, Qt::Key_Return);
        QVERIFY(!menu.isVisible());
        QCOMPARE(clip->text(), updated.content);
        QCOMPARE(paste.count(), 1);
        QCOMPARE(manager.library.items().first().count, 1);
        QVERIFY(manager.update({{"autopaste", false}}));
        menu.openAt(0, {0, 0, 40, 40});
        QTest::keyClick(search, Qt::Key_Return);
        QCOMPARE(paste.count(), 1);
        QCOMPARE(manager.library.items().first().count, 2);
    }

    void selectionAndLazyPages()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        const auto a = Entry::read({{"name", "词条甲"}, {"content", "第一条"}, {"category", "A"}, {"order", 0}});
        const auto b = Entry::read({{"name", "词条乙"}, {"content", "第二条"}, {"category", "B"}, {"order", 1}});
        QVERIFY(ConfigManager::write(manager.library.file(), LibraryService::serialize({a, b}), error));
        QVERIFY(manager.load(error));
        ThemeManager theme(&manager.config);
        LibraryPage main(&manager, LibraryPage::Snippets), quick(&manager, LibraryPage::Snippets, true);
        main.resize(900, 650);
        main.show();
        auto *grid = main.findChild<EntryList *>();
        auto *popup = quick.findChild<EntryList *>();
        auto *tabs = main.findChild<QTabBar *>();
        auto *search = main.findChild<QLineEdit *>("search");
        QVERIFY(grid && popup && tabs && search);
        QCOMPARE(grid->count(), 2);
        QCOMPARE(popup->count(), 0);
        QSignalSpy reset(grid->model(), &QAbstractItemModel::modelReset);
        grid->setCurrentRow(1);
        main.copySelected();
        QCOMPARE(QApplication::clipboard()->text(), b.content);
        QCOMPARE(grid->current().count, 1);
        QCOMPARE(grid->currentRow(), 1);
        QVERIFY(manager.update({{"ballX", 90}}));
        QCOMPARE(reset.count(), 0);
        QVERIFY(manager.update({{"frequencyFirst", true}}));
        QCOMPARE(grid->currentRow(), 0);
        QCOMPARE(grid->current().id, b.id);
        quick.show();
        QCOMPARE(popup->current().id, b.id);
        quick.hide();
        grid->setCurrentRow(1);
        main.copySelected();
        QCOMPARE(grid->current().id, a.id);
        QCOMPARE(grid->currentRow(), 0);
        main.copySelected();
        quick.show();
        QCOMPARE(popup->entries().first().id, a.id);
        QCOMPARE(popup->entries().first().count, 2);
        tabs->setCurrentIndex(2);
        QCOMPARE(grid->current().id, b.id);
        search->setText("无匹配");
        QCOMPARE(grid->count(), 0);
        main.copySelected();
        QCOMPARE(QApplication::clipboard()->text(), a.content);
        search->clear();
        QCOMPARE(grid->current().id, b.id);
        QVERIFY(manager.update({{"menuViewMode", "list"}}));
        QCOMPARE(grid->columns(), 1);
        QCOMPARE(tabs->currentIndex(), 2);
    }

    void historyAndPresetActions()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        ThemeManager theme(&manager.config);
        manager.clipboard.start();
        LibraryPage history(&manager, LibraryPage::History, true);
        auto *clip = QApplication::clipboard();
        clip->setText("手机号 {日期}");
        QImage img(27, 42, QImage::Format_RGB32);
        img.fill(Qt::green);
        clip->setImage(img);
        auto *data = new QMimeData;
        const QList<QUrl> urls{QUrl::fromLocalFile(manager.library.file()),
                              QUrl::fromLocalFile(dir.filePath("有 空格.txt"))};
        QVERIFY(ConfigManager::write(urls.last().toLocalFile(), "样例", error));
        data->setUrls(urls);
        clip->setMimeData(data);
        QVERIFY(manager.clipboard.load(error));
        QCOMPARE(manager.clipboard.items().size(), 3);
        history.show();
        auto *tabs = history.findChild<QTabBar *>();
        auto *search = history.findChild<QLineEdit *>("search");
        auto *grid = history.findChild<EntryList *>();
        QVERIFY(tabs && search && grid);
        QSignalSpy picked(&history, &LibraryPage::picked);
        tabs->setCurrentIndex(1);
        search->setText("sjh");
        QCOMPARE(grid->count(), 1);
        QTest::keyClick(search, Qt::Key_Return);
        QCOMPARE(clip->text(), "手机号 {日期}");
        search->clear();
        tabs->setCurrentIndex(2);
        history.copySelected();
        QCOMPARE(clip->image().convertToFormat(QImage::Format_RGB32), img);
        tabs->setCurrentIndex(3);
        search->setText("空格");
        history.copySelected();
        QCOMPARE(clip->mimeData()->urls(), urls);
        QCOMPARE(picked.count(), 3);
        QCOMPARE(manager.clipboard.items().size(), 3);
        for (const auto &e : manager.clipboard.items()) QCOMPARE(e.count, 1);
        const auto initial = manager.library.items().first().count;
        LibraryPage presets(&manager, LibraryPage::Presets);
        presets.show();
        auto *list = presets.findChild<EntryList *>();
        QVERIFY(list && list->count());
        presets.copySelected();
        QCOMPARE(clip->text(), list->current().content);
        QCOMPARE(manager.library.items().first().count, initial);
    }

    void backgroundPersistence()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        const auto item = Entry::read({{"name", "后台保存"}, {"content", "已写入"}});
        QVERIFY(manager.save(item));
        manager.clipboard.start();
        QApplication::clipboard()->setText("外部输入");
        QVERIFY(manager.copy(item, {}, true));
        // 独立读者只读磁盘，不调用被测实例的 flush 或 load。
        auto persisted = [&] {
            LibraryService reader(manager.library.file());
            if (!reader.load(error) || reader.items().first().count != 1) return false;
#ifdef Q_OS_WIN
            ClipboardService history(&manager.config);
            if (!history.load(error) || history.items().isEmpty()
                || history.items().first().content != "外部输入") return false;
#endif
            return true;
        };
        QTRY_VERIFY_WITH_TIMEOUT(persisted(), 3000);
    }
};

QTEST_MAIN(CopyTests)
#include "tst_copy.moc"
