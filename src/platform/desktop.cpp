#include "platform/desktop.h"

#include <QGuiApplication>
#include <QTimer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dpapi.h>
#endif

namespace jy {

Desktop::Desktop()
{
    qApp->installNativeEventFilter(this);
}

Desktop::~Desktop()
{
    unbind();
    qApp->removeNativeEventFilter(this);
}

void Desktop::unbind()
{
#ifdef Q_OS_WIN
    for (int id : std::as_const(m_ids)) UnregisterHotKey(nullptr, id);
#endif
    m_ids.clear();
}

QStringList Desktop::bind(const QString &library, const QString &history)
{
    unbind();
    QStringList failed;
    const QStringList keys{library, history};
    for (int i = 0; i < keys.size(); ++i) {
        if (keys[i].isEmpty()) continue;
#ifdef Q_OS_WIN
        const auto sequence = QKeySequence::fromString(keys[i]);
        if (sequence.count() != 1) {
            failed << keys[i];
            continue;
        }
        const auto key = sequence[0];
        const auto mods = key.keyboardModifiers();
        UINT flags = MOD_NOREPEAT;
        if (mods & Qt::ControlModifier) flags |= MOD_CONTROL;
        if (mods & Qt::AltModifier) flags |= MOD_ALT;
        if (mods & Qt::ShiftModifier) flags |= MOD_SHIFT;
        if (mods & Qt::MetaModifier) flags |= MOD_WIN;
        int vk = key.key();
        if (vk >= Qt::Key_F1 && vk <= Qt::Key_F24) vk = VK_F1 + vk - Qt::Key_F1;
        else if (vk != Qt::Key_Space && !(vk >= 'A' && vk <= 'Z') && !(vk >= '0' && vk <= '9')) vk = 0;
        if (vk && mods && RegisterHotKey(nullptr, 101 + i, flags, vk)) {
            m_ids << 101 + i;
            continue;
        }
#endif
        failed << keys[i];
    }
    return failed;
}

bool Desktop::nativeEventFilter(const QByteArray &, void *message, qintptr *)
{
#ifdef Q_OS_WIN
    const auto *msg = static_cast<MSG *>(message);
    if (msg->message == WM_HOTKEY && m_ids.contains(int(msg->wParam))) {
        emit triggered(msg->wParam == 102);
        return true;
    }
#else
    Q_UNUSED(message)
#endif
    return false;
}

void Desktop::rememberTarget()
{
#ifdef Q_OS_WIN
    const HWND hwnd = GetForegroundWindow();
    DWORD pid = 0;
    if (hwnd && GetWindowThreadProcessId(hwnd, &pid) && pid != GetCurrentProcessId())
        m_target = reinterpret_cast<quintptr>(hwnd);
    else
        m_target = 0;
#endif
}

quint32 Desktop::clipboardSequence()
{
#ifdef Q_OS_WIN
    return QGuiApplication::platformName() == "windows" ? GetClipboardSequenceNumber() : 0;
#else
    return 0;
#endif
}

void Desktop::paste(quint32 sequence)
{
#ifdef Q_OS_WIN
    const HWND target = reinterpret_cast<HWND>(m_target);
    m_target = 0;
    if (!sequence || clipboardSequence() != sequence) {
        emit clipboardReplaced();
        return;
    }
    const auto foreground = GetForegroundWindow();
    DWORD owner = 0;
    if (foreground) GetWindowThreadProcessId(foreground, &owner);
    if ((foreground && foreground != target && owner != GetCurrentProcessId())
        || !target || !IsWindow(target) || !SetForegroundWindow(target)) {
        emit pasteFailed();
        return;
    }
    // 只向刚才的前台窗口粘贴。延时期间切走或按着修饰键时保留剪贴板。
    QTimer::singleShot(110, this, [this, target, sequence] {
        if (clipboardSequence() != sequence) {
            emit clipboardReplaced();
            return;
        }
        if (GetForegroundWindow() != target
            || ((GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_SHIFT)
                | GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000)) {
            emit pasteFailed();
            return;
        }
        INPUT input[4]{};
        for (int i = 0; i < 4; ++i) {
            input[i].type = INPUT_KEYBOARD;
            input[i].ki.wVk = (i == 0 || i == 3) ? VK_CONTROL : 'V';
            if (i >= 2) input[i].ki.dwFlags = KEYEVENTF_KEYUP;
        }
        if (SendInput(4, input, sizeof(INPUT)) != 4) emit pasteFailed();
    });
#else
    Q_UNUSED(sequence)
    emit pasteFailed();
#endif
}

QByteArray Desktop::protect(const QByteArray &data, bool decrypt, QString &error)
{
    error.clear();
#ifdef Q_OS_WIN
    DATA_BLOB input{DWORD(data.size()), reinterpret_cast<BYTE *>(const_cast<char *>(data.constData()))};
    DATA_BLOB output{};
    const bool ok = decrypt
        ? CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptProtectData(&input, L"JianYiOrbitPaste", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (ok) {
        QByteArray result(reinterpret_cast<char *>(output.pbData), output.cbData);
        SecureZeroMemory(output.pbData, output.cbData);
        LocalFree(output.pbData);
        return result;
    }
#else
    Q_UNUSED(data)
    Q_UNUSED(decrypt)
#endif
    error = tr("当前系统账户无法加密或解密数据，原文件已保留。");
    return {};
}

} // namespace jy
