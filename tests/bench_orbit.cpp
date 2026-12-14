#include "managers/orbitmanager.h"
#include "managers/thememanager.h"
#include "platform/desktop.h"
#include "services/historysearch.h"
#include "widgets/pages/librarypage.h"

#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace jy;

namespace {

QJsonObject metrics;

void check(bool ok)
{
    if (!ok) qFatal("Benchmark validation failed");
}

// 预热 3 次，保留全部原始样本。UI 项包含本轮已排队的界面事件，不含异步写盘。
template<typename Action>
void measure(const QString &key, int n, Action action)
{
    QList<double> samples;
    QJsonArray raw;
    for (int i = -3; i < n; ++i) {
        QElapsedTimer clock;
        clock.start();
        action(i + 3);
        QCoreApplication::processEvents();
        const double ms = clock.nsecsElapsed() / 1e6;
        if (i < 0) continue;
        samples << ms;
        raw.append(ms);
    }
    std::sort(samples.begin(), samples.end());
    const double median = samples[n / 2], p95 = samples[int(std::ceil(n * 0.95)) - 1];
    metrics[key] = QJsonObject{{"medianMs", median}, {"p95Ms", p95}, {"samplesMs", raw}};
    std::printf("%-26s %9.3f %9.3f ms\n", qPrintable(key), median, p95);
    std::fflush(stdout);
}

Entries fixtures(int size)
{
    Entries entries;
    for (int i = 0; i < size; ++i) {
        Entry e;
        e.id = QString::number(i);
        e.name = QString("手机号与项目编号 %1").arg(i);
        e.category = QString("分组 %1").arg(i % 12);
        e.content = QString("测试 %1\n").arg(i) + QString("这是一段合成的常用语，用于统计复制和筛选开销。").repeated(4);
        e.updated = "2026-01-01T00:00:00.000Z";
        entries << e;
    }
    return entries;
}

void library(int size)
{
    QTemporaryDir temp;
    check(temp.isValid());
    QString error;
    OrbitManager app(temp.path());
    const auto fixture = LibraryService::serialize(fixtures(size));
    check(ConfigManager::write(app.library.file(), fixture, error));
    check(app.load(error));
    ThemeManager theme(&app.config);
    LibraryPage main(&app, LibraryPage::Snippets), popup(&app, LibraryPage::Snippets, true);
    main.resize(960, 700);
    main.show();
    auto *search = main.findChild<QLineEdit *>("search");
    check(search);
    const QString suffix = QString::number(size);
    const auto sample = app.library.items().first();
    measure("search_ui_" + suffix, 31, [&](int i) { search->setText(i % 2 ? "sjh" : "手机号"); });
    search->clear();
    measure("copy_ui_" + suffix, 31, [&](int) {
        main.copySelected();
        check(QApplication::clipboard()->text() == sample.content);
    });
    check(app.library.load(error));
    check(app.library.items().first().count == 34);
    measure("position_ui_" + suffix, 31, [&](int i) { check(app.update({{"ballX", i}})); });
    main.hide();
    // 每组 10 次连续复制，强制重新读取以核对持久化计数，计入等待和读取开销。
    measure("copy10_reload_" + suffix, 11, [&](int i) {
        for (int j = 0; j < 10; ++j) check(app.copy(sample, {}, true));
        check(app.library.load(error));
        check(app.library.items().first().count == 34 + 10 * (i + 1));
    });
}

void longHistorySearch()
{
    auto items = fixtures(500);
    for (auto &e : items) e.content = QString(10000, QChar(0x4e00)) + e.id;
    HistorySearch index;
    measure("search_long_cached", 11, [&](int i) {
        const auto result = index.find({}, items, i % 2 ? "zzzz" : "zzz", {}, 0);
        check(result.error.isEmpty() && result.items.isEmpty());
    });
}

void history(bool media)
{
    QTemporaryDir temp;
    check(temp.isValid());
    QString error;
    OrbitManager app(temp.path());
    check(app.load(error));
    check(app.update({{"textMax", 500}}));
    QRandomGenerator rng(123);
    QImage image(512, 512, QImage::Format_RGB32);
    QJsonArray seed;
    for (int i = 0; i < (media ? 3 : 0); ++i) {
        for (int row = 0; row < image.height(); ++row) {
            auto *pixels = reinterpret_cast<QRgb *>(image.scanLine(row));
            for (int x = 0; x < image.width(); ++x) pixels[x] = rng.generate() | 0xff000000;
        }
        Entry entry;
        entry.image = ClipboardService::encode(image);
        entry.id = QString("image-%1").arg(i);
        check(!entry.image.isEmpty());
        seed.append(entry.json(true));
    }
    // 文本历史用相同的存储格式一次性预置，避免把 500 次初始化写入算进基准。
    for (auto e : fixtures(500)) {
        e.count = 1;
        e.created = e.updated;
        seed.append(e.json(true));
    }
    const auto bytes = Desktop::protect(QJsonDocument(seed).toJson(QJsonDocument::Compact), false, error);
    check(error.isEmpty() && ConfigManager::write(app.config.path("history.dat"), bytes, error));
    check(app.clipboard.load(error));
    app.clipboard.start();
    ThemeManager theme(&app.config);
    LibraryPage first(&app, LibraryPage::History), second(&app, LibraryPage::History, true);
    const QString suffix = media ? "mixed" : "text";
    auto *clip = QApplication::clipboard();
    HistorySearch index;
    measure("search_cached_" + suffix, 31, [&](int i) {
        auto result = index.find(app.clipboard.database(), app.clipboard.items(), i % 2 ? "cs" : "测试", {}, 0);
        check(result.error.isEmpty() && result.items.size() == 500);
    });
    measure("capture_ui_" + suffix, 31, [&](int i) {
        const auto text = QString("外部文本 %1").arg(i);
        clip->setText(text);
        check(app.clipboard.items().first().content == text);
    });
    check(app.clipboard.load(error));
    check(app.clipboard.items().size() == (media ? 503 : 500));
    measure("capture10_flush_" + suffix, 11, [&](int i) {
        for (int j = 0; j < 10; ++j) clip->setText(QString("仅保存 %1").arg(i * 10 + j));
        check(app.clipboard.flush(error));
    });
    check(app.clipboard.load(error));
    auto firstRecord = app.clipboard.items().first();
    check(app.clipboard.resolve(firstRecord, error) && firstRecord.content == "仅保存 139");
    measure("capture10_reload_" + suffix, 11, [&](int i) {
        for (int j = 0; j < 10; ++j) clip->setText(QString("连续复制 %1").arg(i * 10 + j));
        check(app.clipboard.load(error));
        auto record = app.clipboard.items().first();
        check(app.clipboard.resolve(record, error) && record.content == QString("连续复制 %1").arg(i * 10 + 9));
    });
}

} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    check(app.platformName() == "offscreen" && app.arguments().size() == 2);
    app.setQuitOnLastWindowClosed(false);
    library(62);
    library(5000);
#ifdef Q_OS_WIN
    history(false);
    history(true);
    longHistorySearch();
#endif
    QString error;
    check(ConfigManager::write(app.arguments().at(1), QJsonDocument(metrics).toJson(), error));
}
