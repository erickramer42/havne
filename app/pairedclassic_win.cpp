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
