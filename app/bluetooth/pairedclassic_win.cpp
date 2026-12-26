#include "pairedclassic.h"

#include <winsock2.h>
#include <windows.h>
#include <bluetoothapis.h>

QVariantList pairedClassicDevices(bool* ok)
{
    QVariantList rows;
    BLUETOOTH_DEVICE_SEARCH_PARAMS search{};
    search.dwSize = sizeof(search);
    search.fReturnAuthenticated = TRUE;
    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    const HBLUETOOTH_DEVICE_FIND find =
        BluetoothFindFirstDevice(&search, &info);
    if (find == nullptr) {
        *ok = GetLastError() == ERROR_NO_MORE_ITEMS;
        return rows;
    }
    *ok = true;
    do {
        const BYTE* b = info.Address.rgBytes;
        const QString address =
            QString::asprintf("%02X:%02X:%02X:%02X:%02X:%02X", b[5], b[4], b[3],
                              b[2], b[1], b[0]);
        rows.append(pairedRow(QString::fromWCharArray(info.szName), address,
                              info.ulClassofDevice));
    } while (BluetoothFindNextDevice(find, &info));
    BluetoothFindDeviceClose(find);
    return rows;
}

namespace {

QStringList subKeys(HKEY key)
{
    QStringList names;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD len = 256;
        if (RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr,
                          nullptr) != ERROR_SUCCESS) {
            break;
        }
        names.append(QString::fromWCharArray(name, static_cast<int>(len)));
    }
    return names;
}

}

QVariantMap bluetoothComPorts()
{
    QVariantMap ports;
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Enum\\BTHENUM", 0,
                      KEY_READ, &root) != ERROR_SUCCESS) {
        return ports;
    }
    for (const QString& group : subKeys(root)) {
        if (!isSerialProfileUuid(group.mid(1))) {
            continue;
        }
        HKEY groupKey = nullptr;
        if (RegOpenKeyExW(root, reinterpret_cast<const wchar_t*>(group.utf16()),
                          0, KEY_READ, &groupKey) != ERROR_SUCCESS) {
            continue;
        }
        for (const QString& instance : subKeys(groupKey)) {
            const qsizetype tail = instance.lastIndexOf(QLatin1Char('_'));
            const qsizetype amp = instance.lastIndexOf(QLatin1Char('&'));
            if (tail < 0 || amp < 0 || tail - amp - 1 != 12) {
                continue;
            }
            const QString hex = instance.mid(amp + 1, 12).toUpper();
            if (hex == QLatin1String("000000000000")) {
                continue;
            }
            const QString path = instance + QStringLiteral("\\Device Parameters");
            HKEY params = nullptr;
            if (RegOpenKeyExW(groupKey,
                              reinterpret_cast<const wchar_t*>(path.utf16()), 0,
                              KEY_READ, &params) != ERROR_SUCCESS) {
                continue;
            }
            wchar_t port[64] = {};
            DWORD bytes = sizeof(port) - sizeof(wchar_t);
            DWORD type = 0;
            if (RegQueryValueExW(params, L"PortName", nullptr, &type,
                                 reinterpret_cast<LPBYTE>(port),
                                 &bytes) == ERROR_SUCCESS &&
                type == REG_SZ) {
                QString address;
                for (int i = 0; i < 12; i += 2) {
                    address += (i > 0 ? QStringLiteral(":") : QString()) +
                               hex.mid(i, 2);
                }
                ports.insert(QString::fromWCharArray(port), address);
            }
            RegCloseKey(params);
        }
        RegCloseKey(groupKey);
    }
    RegCloseKey(root);
    return ports;
}
