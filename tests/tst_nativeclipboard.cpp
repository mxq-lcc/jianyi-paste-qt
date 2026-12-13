#include "managers/orbitmanager.h"
#include "platform/desktop.h"

#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <qt_windows.h>
#include <shellapi.h>
#include <algorithm>
#include <thread>

using namespace jy;

namespace {

// Windows 为每个窗口站分配独立剪贴板。任何隔离步骤失败都禁止回退到当前桌面。
bool isolated(const QString &expected)
{
    auto station = GetProcessWindowStation();
    USEROBJECTFLAGS flags{};
    wchar_t name[256]{};
    return GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), nullptr)
        && !(flags.dwFlags & WSF_VISIBLE)
        && GetUserObjectInformationW(station, UOI_NAME, name, sizeof(name), nullptr)
        && QString::fromWCharArray(name) == expected;
}

bool enterStation(const QString &name)
{
    auto station = CreateWindowStationW(name.toStdWString().c_str(), 0, WINSTA_ALL_ACCESS, nullptr);
    if (!station || GetLastError() == ERROR_ALREADY_EXISTS || !SetProcessWindowStation(station)) return false;
    auto desktop = CreateDesktopW(L"OrbitTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    return desktop && SetThreadDesktop(desktop) && isolated(name);
}

class ClipboardLock {
public:
    explicit ClipboardLock(HWND hwnd = nullptr) : open(OpenClipboard(hwnd)) {}
    ~ClipboardLock() { if (open) CloseClipboard(); }
    bool open;
};

} // namespace

class NativeClipboardTests final : public QObject {
    Q_OBJECT
private slots:
    void unicodeAndSequence()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        manager.clipboard.start();
        Entry entry;
        entry.content = "简一 🌌\n第二行\t{日期}";
        QVERIFY(manager.copy(entry));
        const auto sequence = manager.clipboard.sequence();
        QVERIFY(sequence);
        {
            ClipboardLock clipboard;
            QVERIFY(clipboard.open);
            HANDLE data = GetClipboardData(CF_UNICODETEXT);
            QVERIFY(data);
            const auto *raw = static_cast<const wchar_t *>(GlobalLock(data));
            QVERIFY(raw);
            const auto value = QString::fromWCharArray(raw);
            GlobalUnlock(data);
            QCOMPARE(value, "简一 🌌\r\n第二行\t{日期}");
        }
        QCoreApplication::processEvents();
        QVERIFY(manager.clipboard.items().isEmpty());
        // 只向同一隔离窗口站的隐藏原生编辑框发送 WM_PASTE，无键盘模拟。
        HWND edit = CreateWindowExW(0, L"EDIT", L"", ES_MULTILINE, 0, 0, 320, 180,
                                    nullptr, nullptr, nullptr, nullptr);
        QVERIFY(edit);
        SendMessageW(edit, WM_PASTE, 0, 0);
        wchar_t pasted[128]{};
        GetWindowTextW(edit, pasted, 128);
        DestroyWindow(edit);
        QCOMPARE(QString::fromWCharArray(pasted), "简一 🌌\r\n第二行\t{日期}");
        entry.content = "再次复制";
        QVERIFY(manager.copy(entry));
        QVERIFY(manager.clipboard.sequence() != sequence);
        Desktop desktop;
        QSignalSpy changed(&desktop, &Desktop::clipboardReplaced);
        desktop.paste(sequence); // 无目标，校验旧序号必须在激活窗口前失败。
        QCOMPARE(changed.count(), 1);
    }

    void bitmap()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        QImage image(19, 23, QImage::Format_RGB32);
        image.fill(QColor("#183bd1"));
        Entry entry;
        entry.image = ClipboardService::encode(image);
        QVERIFY(manager.copy(entry));
        ClipboardLock clipboard;
        QVERIFY(clipboard.open);
        const auto data = GetClipboardData(CF_DIB);
        QVERIFY(data);
        const auto *dib = static_cast<const BITMAPINFOHEADER *>(GlobalLock(data));
        QVERIFY(dib);
        const int width = dib->biWidth, height = qAbs(dib->biHeight);
        GlobalUnlock(data);
        QCOMPARE(QSize(width, height), image.size());
    }

    void multipleFiles()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        Entry entry;
        for (const QString &name : {"中文 文件一.txt", "two #2.txt"}) {
            entry.files << dir.filePath(name);
            QVERIFY(ConfigManager::write(entry.files.last(), "x", error));
        }
        QVERIFY(manager.copy(entry));
        ClipboardLock clipboard;
        QVERIFY(clipboard.open);
        auto files = static_cast<HDROP>(GetClipboardData(CF_HDROP));
        QVERIFY(files);
        QCOMPARE(DragQueryFileW(files, 0xffffffff, nullptr, 0), 2u);
        for (int i = 0; i < 2; ++i) {
            wchar_t buffer[1024]{};
            QVERIFY(DragQueryFileW(files, i, buffer, 1024));
            QCOMPARE(QDir::fromNativeSeparators(QString::fromWCharArray(buffer)), entry.files[i]);
        }
    }

    void nativeToHistory()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        manager.clipboard.start();
        auto owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        QVERIFY(owner);
        const wchar_t content[] = L"外部复制 🌌";
        const auto write = [&](bool allow = true) {
            ClipboardLock clipboard(owner);
            QVERIFY(clipboard.open);
            QVERIFY(EmptyClipboard());
            const auto data = GlobalAlloc(GMEM_MOVEABLE, sizeof(content));
            QVERIFY(data);
            auto *buffer = GlobalLock(data);
            QVERIFY(buffer);
            memcpy(buffer, content, sizeof(content));
            GlobalUnlock(data);
            QVERIFY(SetClipboardData(CF_UNICODETEXT, data));
            if (!allow) {
                const auto flag = GlobalAlloc(GHND, sizeof(DWORD));
                QVERIFY(flag);
                QVERIFY(SetClipboardData(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"), flag));
            }
        };
        write(false);
        QVERIFY(QMetaObject::invokeMethod(QApplication::clipboard(), "dataChanged"));
        QVERIFY(manager.clipboard.items().isEmpty());
        write();
        QTRY_COMPARE_WITH_TIMEOUT(manager.clipboard.items().size(), 1, 1500);
        QCOMPARE(manager.clipboard.items().first().content, QString::fromWCharArray(content));
        QVERIFY(QMetaObject::invokeMethod(QApplication::clipboard(), "dataChanged"));
        QCOMPARE(manager.clipboard.items().first().count, 1);
        write();
        QTRY_COMPARE_WITH_TIMEOUT(manager.clipboard.items().first().count, 2, 1500);
        QVERIFY(manager.copy(manager.clipboard.items().first()));
        QTest::qWait(40);
        QCOMPARE(manager.clipboard.items().first().count, 2);
        DestroyWindow(owner);
    }

    void lockedClipboard()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        auto entry = manager.library.items().first();
        entry.content = "第一次";
        QVERIFY(manager.copy(entry));
        QSignalSpy success(&manager, &OrbitManager::copied);
        QSignalSpy failure(&manager, &OrbitManager::failed);
        QSemaphore ready, release;
        bool locked = false;
        const auto desktop = GetThreadDesktop(GetCurrentThreadId());
        std::thread holder([&] {
            if (SetThreadDesktop(desktop)) locked = OpenClipboard(nullptr);
            ready.release();
            release.tryAcquire(1, 4000);
            if (locked) CloseClipboard();
        });
        ready.acquire();
        entry.content = "占用时不应报告成功";
        const bool ok = manager.copy(entry, {}, true);
        release.release();
        holder.join();
        QVERIFY(locked);
        QVERIFY(!ok);
        QCOMPARE(success.count(), 0);
        QCOMPARE(failure.count(), 1);
        QCOMPARE(manager.library.items().first().count, entry.count);
    }

    void repeatedRoundTrips()
    {
        QTemporaryDir dir;
        OrbitManager manager(dir.path());
        QString error;
        QVERIFY(manager.load(error));
        const auto entry = Entry::read({{"name", "连续复制"}, {"content", "文本 {序号} 🌌"}});
        QVERIFY(manager.save(entry));
        manager.clipboard.start();
        QList<double> samples;
        for (int i = 0; i < 100; ++i) {
            const auto value = QString::number(i);
            QElapsedTimer timer;
            timer.start();
            QVERIFY(manager.copy(entry, {{"序号", value}}, true));
            ClipboardLock clipboard;
            QVERIFY(clipboard.open);
            const auto data = GetClipboardData(CF_UNICODETEXT);
            QVERIFY(data);
            const auto *buffer = static_cast<const wchar_t *>(GlobalLock(data));
            QVERIFY(buffer);
            const auto text = QString::fromWCharArray(buffer);
            GlobalUnlock(data);
            QCOMPARE(text, QString("文本 %1 🌌").arg(i));
            samples << timer.nsecsElapsed() / 1e6;
        }
        QCoreApplication::processEvents();
        QVERIFY(manager.clipboard.items().isEmpty());
        QVERIFY(manager.library.load(error));
        QCOMPARE(manager.library.items().first().count, 100);
        std::sort(samples.begin(), samples.end());
        qInfo("Windows CF_UNICODETEXT (100) median %.3f ms, p95 %.3f ms",
              (samples.at(49) + samples.at(50)) / 2.0, samples.at(94));
    }
};

int main(int argc, char **argv)
{
    const QString name = "OrbitClipboard-" + Entry::newId();
    if (!enterStation(name)) {
        qWarning("Cannot isolate the Windows clipboard, skipping (Win32 %lu)", GetLastError());
        return 77;
    }
    qputenv("QT_QPA_PLATFORM", "windows");
    QApplication app(argc, argv);
    if (!isolated(name) || app.platformName() != "windows") return 77;
    NativeClipboardTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_nativeclipboard.moc"
