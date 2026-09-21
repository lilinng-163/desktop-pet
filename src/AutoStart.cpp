#include "AutoStart.h"

#include "Win32Header.h" // after the Qt headers: see the note in that file

#include <QCoreApplication>
#include <QDir>

namespace pet {

namespace {

constexpr const wchar_t *kRunKey    = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t *kValueName = L"DesktopPet";

// The install path routinely contains spaces, so the registered command has to
// be quoted; Windows parses this value as a command line.
QString quotedExePath()
{
    return QStringLiteral("\"%1\"")
        .arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
}

} // namespace

QString autoStartCommand()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return QString();

    wchar_t buf[2048] = {};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    const LONG rc = RegQueryValueExW(key, kValueName, nullptr, &type,
                                     reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(key);

    if (rc != ERROR_SUCCESS || type != REG_SZ || size == 0)
        return QString();
    // size counts bytes and includes the terminator.
    return QString::fromWCharArray(buf, int(size / sizeof(wchar_t)) - 1).trimmed();
}

bool isAutoStartEnabled()
{
    const QString registered = autoStartCommand();
    if (registered.isEmpty())
        return false;

    // Compare the paths with the quotes and case ignored.  Anything else would
    // report "off" for an entry the installer wrote, and the checkbox would
    // then fight the registry every time the menu opened.
    QString a = registered;
    a.remove(QLatin1Char('"'));
    QString b = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    b.remove(QLatin1Char('"'));
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

bool setAutoStartEnabled(bool enabled)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    LONG rc = ERROR_SUCCESS;
    if (enabled) {
        const std::wstring command = quotedExePath().toStdWString();
        rc = RegSetValueExW(key, kValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(command.c_str()),
                            DWORD((command.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(key, kValueName);
        // Already absent is the state being asked for, not a failure.
        if (rc == ERROR_FILE_NOT_FOUND)
            rc = ERROR_SUCCESS;
    }

    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

} // namespace pet
