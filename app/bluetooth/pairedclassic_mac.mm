#include "pairedclassic.h"

#import <IOBluetooth/IOBluetooth.h>

QVariantList pairedClassicDevices(bool* ok)
{
    *ok = true;
    QVariantList rows;
    @autoreleasepool {
        for (IOBluetoothDevice* device in [IOBluetoothDevice pairedDevices]) {
            NSString* address = [device addressString];
            if (address == nil) {
                continue;
            }
            NSString* name = [device name];
            rows.append(pairedRow(
                name != nil ? QString::fromNSString(name) : QString(),
                QString::fromNSString(address)
                    .replace(QLatin1Char('-'), QLatin1Char(':'))
                    .toUpper(),
                static_cast<quint32>([device classOfDevice])));
        }
    }
    return rows;
}

QVariantMap bluetoothComPorts()
{
    return {};
}
