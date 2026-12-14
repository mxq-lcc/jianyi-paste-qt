#include "managers/orbitmanager.h"
#include "managers/thememanager.h"
#include "platform/desktop.h"
#include "services/historyrepository.h"
#include "services/historysearch.h"
#include "widgets/entrylist.h"
#include "widgets/pages/librarypage.h"
#include "widgets/quickwindow.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QLabel>
#include <QMimeData>
#include <QSemaphore>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace jy;

static Entry readRecord(const ClipboardService &clips, int row)
{
    Entry entry = clips.items().value(row);
    QString error;
    if (!clips.resolve(entry, error)) QTest::qFail(qPrintable(error), __FILE__, __LINE__);
    return entry;
}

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

    void literalCopy()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        const auto entry = Entry::read({{"content", "{姓名} {日期} {剪贴板}"}, {"literal", true}});
        QVERIFY(manager.save(entry));
        QVERIFY(manager.library.load(error));
        QVERIFY(manager.copy(manager.library.items().first(), {{"姓名", "测试"}}, true));
        QCOMPARE(QApplication::clipboard()->text(), entry.content);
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
        QCOMPARE(readRecord(reopened.clipboard, 0).content, "外部 999");
        QCOMPARE(readRecord(reopened.clipboard, 499).content, "外部 500");
        const auto encrypted = ConfigManager::read(dir.filePath("history.db"), error);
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
    void pagingAndSearch()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        auto &clips = manager.clipboard;
        clips.start();
        auto *clip = QApplication::clipboard();
        clips.pause(5);
        clip->setText("暂停期间不要收录");
        QVERIFY(clips.items().isEmpty());
        clips.pause(0);
        for (int i = 0; i < 123; ++i)
            clip->setText(i == 0 ? QString("跨页查找") : QString("示例 %1").arg(i));
        QVERIFY2(clips.load(error), qPrintable(error));
        QCOMPARE(clips.items().size(), 123);
        for (const auto &e : clips.items()) {
            QCOMPARE(e.deferredKind, "text");
            QVERIFY(e.content.isEmpty());
        }
        LibraryPage page(&manager, LibraryPage::History, true);
        page.resize(760, 500);
        page.show();
        auto *grid = page.findChild<EntryList *>();
        auto *search = page.findChild<QLineEdit *>("search");
        QVERIFY(grid && search);
        QCOMPARE(grid->count(), 50);
        QCOMPARE(grid->current().content, "示例 122");
        QTest::keyClick(search, Qt::Key_PageDown);
        QCOMPARE(grid->current().content, "示例 72");
        QTest::keyClick(search, Qt::Key_PageDown);
        QCOMPARE(grid->count(), 23);
        QTest::keyClick(search, Qt::Key_PageUp);
        QCOMPARE(grid->count(), 50);
        search->setText("示例");
        search->setText("kycz");
        QTRY_COMPARE(grid->count(), 1);
        QCOMPARE(grid->current().content, "跨页查找");
        search->setText("查找");
        QTRY_COMPARE(grid->count(), 1);
        page.copySelected();
        QCOMPARE(clip->text(), "跨页查找");
        search->clear();
        clip->setText("跨页查找");
        QCOMPARE(clips.items().size(), 123);
        QCOMPARE(clips.items().first().count, 2);
    }

    void searchWithUnreadableRows()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        auto &clips = manager.clipboard;
        clips.start();
        for (int i = 0; i < 111; ++i) QApplication::clipboard()->setText(QString("记录-%1").arg(i));
        QVERIFY(clips.load(error));
        const auto dbName = Entry::newId();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", dbName);
            db.setDatabaseName(clips.database());
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.prepare("UPDATE contents SET payload=? WHERE id=?"));
            q.addBindValue(QByteArray("damaged"));
            q.addBindValue(clips.items().at(3).id);
            QVERIFY(q.exec());
            QCOMPARE(q.numRowsAffected(), 1);
            QVERIFY(q.prepare("DELETE FROM contents WHERE id=?"));
            q.addBindValue(clips.items().at(57).id);
            QVERIFY(q.exec());
            QCOMPARE(q.numRowsAffected(), 1);
        }
        QSqlDatabase::removeDatabase(dbName);
        QVERIFY(clips.load(error));
        auto broken = clips.items().at(3);
        QVERIFY(!clips.resolve(broken, error));
        QVERIFY(!error.isEmpty());
        HistorySearch index;
        for (const QString query : {"jl", "记录"}) {
            const auto result = index.find(clips.database(), clips.items(), query, {}, 0);
            QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
            QCOMPARE(result.skipped, 2);
            QCOMPARE(result.items.size(), 109);
        }
        HistorySearch unavailable;
        const auto failure = unavailable.find(dir.filePath("missing.db"), clips.items(), "记录", {}, 0);
        QVERIFY(!failure.error.isEmpty() && failure.items.isEmpty());
        LibraryPage page(&manager, LibraryPage::History, true);
        page.show();
        auto *list = page.findChild<EntryList *>();
        auto *search = page.findChild<QLineEdit *>("search");
        QVERIFY(list && search);
        QCOMPARE(list->count(), 49);
        search->setText("记录-0");
        QTRY_COMPARE(list->count(), 1);
        QCOMPARE(list->current().content, "记录-0");
        bool reported = false;
        for (auto *label : page.findChildren<QLabel *>()) reported |= label->text().contains("跳过 2 条");
        QVERIFY(reported);
        QCOMPARE(clips.items().size(), 111);
    }

    void longHistoryAcceleration()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto file = dir.filePath("长 文本 #1.db");
        Entries rows;
        QString error;
        QByteArray revision;
        for (int i = 0; i < 72; ++i) {
            auto text = QString(36000, QChar(0x4e00)) + "测试样本-" + QString::number(i);
            if (i == 70) text.replace(27000, 8, QStringLiteral("测试目标🌱Ab"));
            auto entry = Entry::read({{"text", text}}, true);
            entry.indexHistory();
            rows << entry;
        }
        const auto saved = HistoryRepository::save(file, rows, {});
        QVERIFY2(saved.error.isEmpty(), qPrintable(saved.error));
        Entries catalog;
        QVERIFY(HistoryRepository::load(file, catalog, revision, error));
        QCOMPARE(catalog.size(), rows.size());
        const auto name = Entry::newId();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(file);
            QVERIFY(db.open());
            QSqlQuery sql(db);
            auto copies = [&]() -> int {
                if (!sql.exec("SELECT count(*) FROM compact_text") || !sql.next()) return -1;
                const int count = sql.value(0).toInt();
                sql.finish();
                return count;
            };
            QCOMPARE(copies(), 72);
            QVERIFY(sql.exec("DROP TABLE compact_text"));
            // 旧库正在被另一个写入者使用时只读搜索，不等待写锁或丢失结果。
            QVERIFY(sql.exec("BEGIN IMMEDIATE"));
            HistorySearch busy;
            auto reading = busy.find(file, catalog, "样本-71", {}, 0);
            QVERIFY(sql.exec("ROLLBACK"));
            QVERIFY(reading.error.isEmpty());
            QCOMPARE(reading.items.size(), 1);
            QVERIFY(!db.tables().contains("compact_text"));
            HistorySearch search;
            qsizetype seen = 0;
            auto cancelled = search.find(file, catalog, "测试", {}, 0, [&](qsizetype n) {
                seen = n;
                ++search.generation;
            });
            QVERIFY(seen > 0 && seen < catalog.size());
            QVERIFY(cancelled.items.isEmpty());
            auto match = search.find(file, catalog, "样本-71", "text", 1);
            QVERIFY2(match.error.isEmpty(), qPrintable(match.error));
            QCOMPARE(match.items.size(), 1);
            QCOMPARE(match.items.first().id, rows.last().id);
            QCOMPARE(copies(), 72);
            const auto emoji = search.find(file, catalog, "测试目标🌱aB", {}, 1);
            QCOMPARE(emoji.items.size(), 1);
            QCOMPARE(emoji.items.first().id, rows[70].id);
            for (int i = 0; i < 2; ++i) {
                const auto pinyin = search.find(file, catalog, "csyb", {}, 1);
                QCOMPARE(pinyin.items.size(), 72);
                QCOMPARE(pinyin.skipped, 0);
            }
            Entries reopened;
            QByteArray current;
            QVERIFY(HistoryRepository::load(file, reopened, current, error));
            QCOMPARE(current, revision);
            QVERIFY(sql.exec("UPDATE compact_text SET payload=x'00' WHERE rowid=(SELECT min(rowid) FROM compact_text)"));
            QVERIFY(HistoryRepository::hydrate(file, reopened, error));
            for (int i = 0; i < rows.size(); ++i) QCOMPARE(reopened[i].content, rows[i].content);
            QVERIFY(sql.prepare("UPDATE contents SET payload=x'00' WHERE id=?"));
            sql.addBindValue(rows[5].id);
            QVERIFY(sql.exec());
            HistorySearch fresh;
            auto damaged = fresh.find(file, catalog, "测试", {}, 0);
            QVERIFY(damaged.error.isEmpty());
            QCOMPARE(damaged.items.size(), 71);
            QCOMPARE(damaged.skipped, 1);
            QVERIFY(HistoryRepository::save(file, {}, revision).error.isEmpty());
            QCOMPARE(copies(), 0);
        }
        QSqlDatabase::removeDatabase(name);
    }

    void enterDuringSearch()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        auto &clips = manager.clipboard;
        clips.start();
        for (int i = 0; i < 101; ++i) QApplication::clipboard()->setText(QString("内容-%1").arg(i));
        QVERIFY(clips.load(error));
        clips.pause(5);
        auto *clip = QApplication::clipboard();
        clip->setText("无关内容");
        LibraryPage page(&manager, LibraryPage::History, true);
        page.show();
        page.activateWindow();
        page.focusSearch();
        auto *list = page.findChild<EntryList *>();
        auto *search = page.findChild<QLineEdit *>("search");
        QVERIFY(list && search);
        QTRY_VERIFY(search->hasFocus());
        QSignalSpy picked(&page, &LibraryPage::picked);
        auto enter = [&](const QString &query) {
            search->setText(query);
            QTest::keyClick(search, Qt::Key_Return);
        };
        enter("内容-81");
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_COMPARE(picked.count(), 1);
        QCOMPARE(clip->text(), "内容-81");
        enter("内容-82");
        search->setText("内容-83");
        QTRY_COMPARE(list->current().content, "内容-83");
        enter("内容-84");
        QTest::keyClick(search, Qt::Key_Escape);
        QTRY_COMPARE(list->current().content, "内容-84");
        enter("内容-85");
        list->setFocus();
        QTRY_COMPARE(list->current().content, "内容-85");
        page.focusSearch();
        QTRY_VERIFY(search->hasFocus());
        enter("不存在的关键词");
        QTRY_VERIFY([&] {
            for (auto *label : page.findChildren<QLabel *>())
                if (label->text().startsWith("0 条")) return true;
            return false;
        }());
        QCOMPARE(picked.count(), 1);
        QCOMPARE(clip->text(), "内容-81");
        enter("内容-87");
        QTRY_COMPARE(picked.count(), 2);
        QCOMPARE(clip->text(), "内容-87");
        enter("内容-86");
        page.hide();
        QTest::qWait(60);
        QCOMPARE(picked.count(), 2);
        QCOMPARE(clip->text(), "内容-87");
        page.show();
        QTRY_COMPARE(list->current().content, "内容-86");
        QCOMPARE(picked.count(), 2);
        QCOMPARE(clip->text(), "内容-87");
    }

    void retentionAndLongText()
    {
        Entry pinned, old, recent, larger;
        pinned.pinned = true;
        pinned.bytes = 200000;
        old.updated = pinned.updated = QDateTime::currentDateTimeUtc().addDays(-10).toString(Qt::ISODateWithMs);
        recent.updated = larger.updated = Entry::timestamp();
        recent.bytes = 600000;
        larger.bytes = 400000;
        old.bytes = 1000;
        const Entries all{recent, larger, old, pinned};
        QCOMPARE(ClipboardService::retained(all, {}).size(), 4);
        QCOMPARE(ClipboardService::retained(all, {{"historyDays", 7}}).size(), 3);
        const auto keep = ClipboardService::retained(all, {{"historyDays", 7}, {"historyMiB", 1}});
        QCOMPARE(keep.size(), 2);
        QCOMPARE(keep.first().bytes, recent.bytes);
        QVERIFY(keep.last().pinned);

        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        auto &clips = manager.clipboard;
        clips.start();
        const QString prefix(100000, 'x');
        auto *clip = QApplication::clipboard();
        clip->setText(prefix + "A");
        clip->setText(prefix + "B");
        QVERIFY(clips.load(error));
        QCOMPARE(clips.items().size(), 2);
        QCOMPARE(clips.items().first().truncatedFrom, 100001);
        QCOMPARE(readRecord(clips, 0).content, prefix);
        clip->setText(prefix + "A");
        QCOMPARE(clips.items().size(), 2);
        QCOMPARE(clips.items().first().count, 2);
        QVERIFY(clips.pin(clips.items().first().id, error));
        QVERIFY(manager.update({{"historyMiB", 1}}));
        for (int i = 0; i < 10; ++i) clip->setText(prefix + QString::number(i));
        QVERIFY(clips.load(error));
        QVERIFY(clips.usage() <= 1048576);
        QCOMPARE(clips.items().size(), 5);
        QVERIFY(clips.items().last().pinned);
    }

    void upgradeSqlite()
    {
        QTemporaryDir dir;
        ConfigManager config(dir.path());
        ClipboardService service(&config);
        QString error;
        QVERIFY(service.load(error));
        service.start();
        QImage image(80, 40, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QApplication::clipboard()->setImage(image);
        QVERIFY(service.flush(error));
        const auto name = Entry::newId();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(service.database());
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("ALTER TABLE state DROP COLUMN catalog"));
            QVERIFY(q.exec("PRAGMA user_version=1"));
        }
        QSqlDatabase::removeDatabase(name);
        QVERIFY2(service.load(error), qPrintable(error));
        QVERIFY(service.load(error));
        QCOMPARE(service.items().first().kind(), "image");
        QVERIFY(service.items().first().image.isEmpty());
        QCOMPARE(readRecord(service, 0).image, ClipboardService::encode(image));
        QApplication::clipboard()->setImage(image);
        QCOMPARE(service.items().size(), 1);
        QCOMPARE(service.items().first().count, 2);
    }

    void migrateHistory()
    {
        QTemporaryDir dir;
        ConfigManager config(dir.path());
        QString error;
        const auto old = config.path("history.dat");
        const auto file = config.path("history.db");
        Entry text = Entry::read({{"text", "private-content-123"}, {"pinned", true}, {"count", 42}}, true);
        Entry files = Entry::read({{"files", QJsonArray{"C:/private-file-123", "D:/示例.txt"}}}, true);
        QImage img(64, 48, QImage::Format_RGB32);
        img.fill(Qt::cyan);
        Entry image = Entry::read({{"image", ClipboardService::encode(img)}}, true);
        const QJsonArray seed{text.json(true), image.json(true), files.json(true)};
        const auto bytes = Desktop::protect(QJsonDocument(seed).toJson(), false, error);
        QVERIFY(!bytes.isEmpty());
        QVERIFY(ConfigManager::write(old, bytes, error));
        ClipboardService service(&config);
        QVERIFY2(service.load(error), qPrintable(error));
        QVERIFY(!QFile::exists(old));
        const auto data = ConfigManager::read(file, error);
        QVERIFY(data.startsWith("SQLite format 3"));
        QVERIFY(!data.contains("private-content-123") && !data.contains("private-file-123"));
        QVERIFY(!data.contains(image.image.toLatin1()) && !data.contains(QByteArray::fromHex("89504e470d0a1a0a")));
        // 模拟事务提交后尚未清理旧文件就退出。
        QVERIFY(ConfigManager::write(old, bytes, error));
        QVERIFY(service.load(error));
        QCOMPARE(service.items().size(), seed.size());
        for (int i = 0; i < seed.size(); ++i) QCOMPARE(readRecord(service, i).json(true), seed.at(i).toObject());
        QVERIFY(!QFile::exists(old));

        const auto name = Entry::newId();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(file);
            QVERIFY(db.open());
            QSqlQuery q(db);
            // 旧内容不能在置顶、重复收录或新增时被改写。
            QVERIFY(q.exec("CREATE TRIGGER keep_payload BEFORE UPDATE ON contents "
                           "BEGIN SELECT RAISE(ABORT,'unexpected rewrite'); END"));
            QVERIFY(q.exec("CREATE TRIGGER keep_rows BEFORE DELETE ON contents "
                           "BEGIN SELECT RAISE(ABORT,'unexpected delete'); END"));
            QVERIFY(service.pin(image.id, error));
            service.start();
            QApplication::clipboard()->setText("新增");
            QApplication::clipboard()->setText(text.content);
            QVERIFY(service.load(error));
            QCOMPARE(service.items().size(), 4);
            QCOMPARE(service.items()[0].count, 43);
            QCOMPARE(readRecord(service, 1).content, "新增");
            QCOMPARE(readRecord(service, 2).image, image.image);
            QVERIFY(service.items()[2].pinned);
            QVERIFY(!service.clear(error));
            QCOMPARE(service.items().size(), 4);
            QVERIFY(q.exec("DROP TRIGGER keep_rows"));
            QVERIFY(service.clear(error));
            QVERIFY(q.exec("SELECT (SELECT count(*) FROM contents), (SELECT count(*) FROM history)"));
            QVERIFY(q.next());
            QCOMPARE(q.value(0).toInt(), 0);
            QCOMPARE(q.value(1).toInt(), 0);
        }
        QSqlDatabase::removeDatabase(name);
        QVERIFY(service.load(error));
        QVERIFY(service.items().isEmpty());
    }

    void failedMigration()
    {
        QTemporaryDir dir;
        ConfigManager config(dir.path());
        const auto old = config.path("history.dat");
        const auto file = config.path("history.db");
        QString error;
        ClipboardService service(&config);
        QVERIFY(ConfigManager::write(old, "damaged", error));
        QVERIFY(!service.load(error));
        QVERIFY(!service.clear(error));
        QCOMPARE(ConfigManager::read(old, error), "damaged");
        QVERIFY(!QFile::exists(file));
        const auto row = Entry::read({{"text", "重复 ID"}}, true).json(true);
        const auto bytes = Desktop::protect(QJsonDocument(QJsonArray{row, row}).toJson(), false, error);
        QVERIFY(ConfigManager::write(old, bytes, error));
        QVERIFY(!service.load(error));
        QCOMPARE(ConfigManager::read(old, error), bytes);
        QVERIFY(!service.clear(error));
        const auto valid = Desktop::protect(QJsonDocument(QJsonArray{row}).toJson(), false, error);
        QVERIFY(ConfigManager::write(old, valid, error));
        QVERIFY2(service.load(error), qPrintable(error));
        QCOMPARE(service.items().size(), 1);
        QVERIFY(service.clear(error));
        QVERIFY(ConfigManager::write(old, valid, error));
        QVERIFY(!service.load(error));
        QCOMPARE(ConfigManager::read(old, error), valid);
        QVERIFY(service.items().isEmpty());
    }

    void staleHistory()
    {
        QTemporaryDir dir;
        ConfigManager config(dir.path());
        QString error;
        ClipboardService first(&config), second(&config);
        QVERIFY(first.load(error));
        first.start();
        QApplication::clipboard()->setText("不被旧快照覆盖");
        QVERIFY(first.flush(error));
        QVERIFY(second.load(error));
        QVERIFY(first.pin(first.items().first().id, error));
        QVERIFY(!second.clear(error));
        QVERIFY(second.load(error));
        QVERIFY(second.items().first().pinned);
    }

    void protectedHistory()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        manager.clipboard.start();
        QSignalSpy failed(&manager, &OrbitManager::failed);
        const auto file = dir.filePath("history.db");
        // 用同名文件夹模拟不可写，恢复路径后重试同一快照。
        QVERIFY(QDir(dir.path()).mkdir("history.db"));
        QApplication::clipboard()->setText("等待存储");
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 3000);
        QVERIFY(!manager.clipboard.load(error));
        QCOMPARE(readRecord(manager.clipboard, 0).content, "等待存储");
        QVERIFY(QDir(dir.path()).rename("history.db", "busy"));
        QVERIFY(manager.clipboard.load(error));
        QCOMPARE(readRecord(manager.clipboard, 0).content, "等待存储");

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
                || readRecord(history, 0).content != "外部输入") return false;
#endif
            return true;
        };
        QTRY_VERIFY_WITH_TIMEOUT(persisted(), 3000);
    }
};

QTEST_MAIN(CopyTests)
#include "tst_copy.moc"
