#include "platform/autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace jy::AutoStart {

static const char *kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const char *kAppName = "JianYiOrbitPaste";

bool isSupported()
{
    return true;
}

bool isEnabled()
{
    QSettings settings(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    const auto command = settings.value(QString::fromLatin1(kAppName)).toString().trimmed();
    const auto path = command.startsWith('"') ? command.section('"', 1, 1) : command;
    return !path.isEmpty() && QFileInfo(path) == QFileInfo(QCoreApplication::applicationFilePath());
}

bool needsRepair()
{
    QSettings settings(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    return settings.contains(QString::fromLatin1(kAppName)) && !isEnabled();
}

bool setEnabled(bool enabled)
{
    QSettings settings(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    if (enabled) {
        const QString cmd = QStringLiteral("\"%1\"").arg(QCoreApplication::applicationFilePath());
        settings.setValue(QString::fromLatin1(kAppName), QDir::toNativeSeparators(cmd));
    } else {
        settings.remove(QString::fromLatin1(kAppName));
    }
    settings.sync();
    return settings.status() == QSettings::NoError;
}

} // namespace jy::AutoStart
