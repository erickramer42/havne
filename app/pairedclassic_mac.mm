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
            rows.append(pairedRow(
                QString::fromNSString([device name]),
                QString::fromNSString(address)
                    .replace(QLatin1Char('-'), QLatin1Char(':'))
                    .toUpper(),
                static_cast<quint32>([device classOfDevice])));
        }
    }
    return rows;
}
