// File/layer: app/bluetooth/bluetoothdevices.cpp | Qt6 Core/Qml (+ Bluetooth on
//             Android), app layer, C++17
// Testing: QML: QmlTest.settings, QmlTest.phone (test_qml); BENCH

#include "bluetoothdevices.h"
#include "bridge/bridgeformats.h"
#include "bridge/sessionbridge.h"

#include <QJSEngine>
#include <QQmlEngine>
#include <QVariantMap>

#include <algorithm>

#include "adapterhints.h"

#ifdef APP_BLUETOOTH
#include "btstream.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QBluetoothLocalDevice>
#include <QCoreApplication>
#include <QPermissions>
#ifndef Q_OS_ANDROID
#include "pairedclassic.h"
#endif
#endif

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>
#endif

namespace {

#ifdef APP_BLUETOOTH
// How long a scan looks for BLE adapters
constexpr int kScanMs = 8000;

QString permissionWord(Qt::PermissionStatus status)
{
    switch (status) {
    case Qt::PermissionStatus::Granted:
        return QStringLiteral("granted");
    case Qt::PermissionStatus::Denied:
        return QStringLiteral("denied");
    case Qt::PermissionStatus::Undetermined:
        break;
    }
    return QStringLiteral("undetermined");
}

void sortByName(QVariantList& rows)
{
    std::sort(
        rows.begin(), rows.end(), [](const QVariant& a, const QVariant& b) {
            return a.toMap()
                       .value(QStringLiteral("name"))
                       .toString()
                       .compare(
                           b.toMap().value(QStringLiteral("name")).toString(),
                           Qt::CaseInsensitive) < 0;
        });
}
#endif

#ifdef Q_OS_ANDROID
// Android's paired devices (BluetoothAdapter.getBondedDevices), which Qt
// doesn't list: { name, address, kind, other }, a device of type LE "ble", any
// other "bt". Needs BLUETOOTH_CONNECT; empty without the adapter.
QVariantList bondedDevices()
{
    QVariantList out;
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    const QJniObject service =
        QJniObject::fromString(QStringLiteral("bluetooth"));
    const QJniObject manager = context.callObjectMethod(
        "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
        service.object<jstring>());
    if (!manager.isValid()) {
        return out;
    }
    const QJniObject adapter = manager.callObjectMethod(
        "getAdapter", "()Landroid/bluetooth/BluetoothAdapter;");
    if (!adapter.isValid()) {
        return out;
    }
    const QJniObject bonded =
        adapter.callObjectMethod("getBondedDevices", "()Ljava/util/Set;");
    if (!bonded.isValid()) {
        return out;
    }
    const QJniObject array =
        bonded.callObjectMethod("toArray", "()[Ljava/lang/Object;");
    if (!array.isValid()) {
        return out;
    }
    QJniEnvironment env;
    const auto items = static_cast<jobjectArray>(array.object());
    const jsize n = env->GetArrayLength(items);
    for (jsize i = 0; i < n; ++i) {
        const QJniObject device =
            QJniObject::fromLocalRef(env->GetObjectArrayElement(items, i));
        if (!device.isValid()) {
            continue;
        }
        const QString address =
            device.callObjectMethod("getAddress", "()Ljava/lang/String;")
                .toString();
        const QString name =
            device.callObjectMethod("getName", "()Ljava/lang/String;")
                .toString();
        const jint type = device.callMethod<jint>("getType", "()I");
        // BluetoothClass major classes of the gear no OBD adapter reports
        // (AUDIO_VIDEO 0x400, WEARABLE 0x700, HEALTH 0x900)
        const QJniObject cls = device.callObjectMethod(
            "getBluetoothClass", "()Landroid/bluetooth/BluetoothClass;");
        const jint major =
            cls.isValid() ? cls.callMethod<jint>("getMajorDeviceClass", "()I")
                          : 0;
        const bool other = major == 0x400 || major == 0x700 || major == 0x900;
        constexpr jint kDeviceTypeLe = 2; // BluetoothDevice.DEVICE_TYPE_LE
        bool serial = false;
        const QJniObject uuids = device.callObjectMethod(
            "getUuids", "()[Landroid/os/ParcelUuid;");
        if (uuids.isValid()) {
            const auto list = static_cast<jobjectArray>(uuids.object());
            const jsize count = env->GetArrayLength(list);
            for (jsize u = 0; u < count && !serial; ++u) {
                const QJniObject uuid = QJniObject::fromLocalRef(
                    env->GetObjectArrayElement(list, u));
                serial = uuid.isValid() &&
                         isSerialProfileUuid(
                             uuid.callObjectMethod("toString",
                                                   "()Ljava/lang/String;")
                                 .toString());
            }
        }
        out.append(QVariantMap{{QStringLiteral("name"), name},
                               {QStringLiteral("address"), address},
                               {QStringLiteral("other"), other},
                               {QStringLiteral("likely"),
                                serial || likelyAdapterName(name)},
                               {QStringLiteral("kind"),
                                type == kDeviceTypeLe ? QStringLiteral("ble")
                                                      : QStringLiteral("bt")}});
    }
    env.checkAndClearExceptions();
    sortByName(out);
    return out;
}
#endif

} // namespace

BluetoothDevices::BluetoothDevices(QObject* parent) : QObject(parent)
{
#ifdef APP_BLUETOOTH
    QBluetoothPermission permission;
    permission.setCommunicationModes(QBluetoothPermission::Access);
    m_permission = permissionWord(qApp->checkPermission(permission));
#endif
}

// The links' streams unregister with them (BtLink's destructor); the
// bridge has closed its sessions by now (attachTo)
BluetoothDevices::~BluetoothDevices() = default;

BluetoothDevices* BluetoothDevices::create(QQmlEngine*, QJSEngine* engine)
{
    if (instance != nullptr) {
        Q_ASSERT(engine->thread() == instance->thread());
        // main() owns it; the engine must never delete it
        QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
        return instance;
    }
    return new BluetoothDevices; // the engine's
}

void BluetoothDevices::attachTo(SessionBridge* bridge)
{
    bridge->setStreamPreparer(
        [this](const QString& uri) { return prepare(uri); });
}

bool BluetoothDevices::available() const
{
#ifdef APP_BLUETOOTH
    return !m_off;
#else
    return false;
#endif
}

bool BluetoothDevices::bleScan()
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

QString BluetoothDevices::pairingPlace()
{
#if defined(Q_OS_ANDROID)
    return tr("Android's Bluetooth settings");
#elif defined(Q_OS_WIN)
    return tr("Windows' Bluetooth settings");
#elif defined(Q_OS_MACOS)
    return tr("System Settings > Bluetooth");
#elif defined(APP_BLUETOOTH)
    return tr("your system's Bluetooth settings");
#else
    return {};
#endif
}

QString BluetoothDevices::noBluetooth(const QString& name)
{
    return tr("%1: this build has no Bluetooth: use the adapter's serial port")
        .arg(name);
}

QString BluetoothDevices::permission() const
{
#ifdef APP_BLUETOOTH
    return m_off ? QStringLiteral("unavailable") : m_permission;
#else
    return QStringLiteral("unavailable");
#endif
}

QVariantList BluetoothDevices::adapters() const
{
    QVariantList all = m_paired;
    for (const QVariant& v : m_scanned) {
        const QString address =
            v.toMap().value(QStringLiteral("address")).toString();
        const bool paired = std::any_of(
            m_paired.cbegin(), m_paired.cend(), [&](const QVariant& p) {
                return p.toMap().value(QStringLiteral("address")).toString() ==
                       address;
            });
        if (!paired) {
            all.append(v);
        }
    }
    return all;
}

QString BluetoothDevices::streamName(const QString& uri)
{
    if (BridgeFormats::streamLink(uri).isEmpty()) {
        return {};
    }
    const ecuio_uri_scheme_t scheme = BridgeFormats::uriScheme(uri);
    QString port = uri.mid(static_cast<qsizetype>(scheme.prefix_len));
    const qsizetype q = port.indexOf(QLatin1Char('?'));
    if (q >= 0) {
        port.truncate(q);
    }
    return port;
}

void BluetoothDevices::setStatus(const QString& status, bool warns)
{
    if (m_status != status || m_statusWarns != warns || m_needsSettings) {
        m_status = status;
        m_statusWarns = warns;
        m_needsSettings = false;
        emit statusChanged();
    }
}

void BluetoothDevices::setScanning(bool scanning)
{
    if (m_scanning != scanning) {
        m_scanning = scanning;
        emit scanningChanged();
    }
}

#ifndef APP_BLUETOOTH

QVariantMap BluetoothDevices::comPortNames() const
{
    return {};
}

void BluetoothDevices::refresh(bool) {}
void BluetoothDevices::userRefresh() {}
void BluetoothDevices::openSettings() {}
void BluetoothDevices::scan() {}

QString BluetoothDevices::prepare(const QString& uri)
{
    const QString name = streamName(uri);
    if (name.isEmpty()) {
        return {};
    }
    return noBluetooth(name);
}

#else

// The refusal's message, and the button to Havne's page in Android's
// settings (needsSettings)
void BluetoothDevices::deniedStatus()
{
    // All three set before the one emit, so a binding never sees the
    // status with the button not yet shown
#ifdef Q_OS_ANDROID
    m_status = tr("Allow Nearby devices for Havne: Android settings > Apps > "
                  "Havne > Permissions");
    m_needsSettings = true;
#elif defined(Q_OS_MACOS)
    m_status = tr("Allow Havne to use Bluetooth: System Settings > Privacy & "
                  "Security > Bluetooth");
    m_needsSettings = false;
#elif defined(Q_OS_WIN)
    m_status = tr("Bluetooth is not available to Havne: turn Bluetooth on in "
                  "Windows Settings > Bluetooth & devices");
    m_needsSettings = false;
#else
    m_status = tr("Bluetooth is not available to Havne: check that the "
                  "adapter is on (bluetoothctl power on) and that your user "
                  "may use BlueZ");
    m_needsSettings = false;
#endif
    m_statusWarns = true;
    emit statusChanged();
}

void BluetoothDevices::setPermission(const QString& permission)
{
    if (m_permission != permission) {
        m_permission = permission;
        emit statusChanged();
    }
}

// Android's answer on the Nearby devices permission (BLUETOOTH_CONNECT and
// BLUETOOTH_SCAN, declared never for location: app/CMakeLists.txt). With
// ask, an undecided one is asked, and the list or the scan runs on a yes.
// After a "Don't allow" Android still shows its dialog the next time, until
// the user has refused twice or chosen not to be asked again: a tap (user)
// asks again, and only an answer of Denied sends the user to Havne's page
// in Android's settings. Seen only (no tap), a refusal just says so.
bool BluetoothDevices::permitted(bool ask, bool forScan, bool user)
{
    QBluetoothPermission permission;
    permission.setCommunicationModes(QBluetoothPermission::Access);
    const Qt::PermissionStatus status = qApp->checkPermission(permission);
    setPermission(permissionWord(status));
    switch (status) {
    case Qt::PermissionStatus::Granted:
        return true;
    case Qt::PermissionStatus::Denied:
        if (!(ask && user)) {
            deniedStatus();
            return false;
        }
        break;
    case Qt::PermissionStatus::Undetermined:
        break;
    }
    if (!ask) {
        return false;
    }
    qApp->requestPermission(
        permission, this, [this, forScan](const QPermission& answer) {
            setPermission(permissionWord(answer.status()));
            if (answer.status() == Qt::PermissionStatus::Granted) {
                if (forScan) {
                    scanNow();
                } else {
                    listPaired();
                }
            } else {
                deniedStatus();
            }
        });
    return false;
}

QVariantMap BluetoothDevices::comPortNames() const
{
#if defined(Q_OS_ANDROID) || !defined(Q_OS_WIN)
    return {};
#else
    QVariantMap names;
    const QVariantMap ports = bluetoothComPorts();
    if (ports.isEmpty()) {
        return names;
    }
    bool ok = false;
    const QVariantList paired = pairedClassicDevices(&ok);
    for (auto it = ports.cbegin(); it != ports.cend(); ++it) {
        for (const QVariant& v : paired) {
            const QVariantMap row = v.toMap();
            if (row.value(QStringLiteral("address")).toString() ==
                it.value().toString()) {
                names.insert(it.key(), row.value(QStringLiteral("name")));
            }
        }
    }
    return names;
#endif
}

void BluetoothDevices::userRefresh()
{
    if (!m_off && permitted(true, false, true)) {
        listPaired();
    }
}

void BluetoothDevices::openSettings()
{
#ifdef Q_OS_ANDROID
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>(
        "io/github/erickramer42/havne/SessionService", "openAppSettings",
        "(Landroid/content/Context;)V", context.object());
#endif
}

void BluetoothDevices::refresh(bool ask)
{
    if (!m_off && permitted(ask, false)) {
        listPaired();
    }
}

void BluetoothDevices::listPaired()
{
    const QBluetoothLocalDevice local;
    if (!local.isValid()) {
        setStatus(tr("This device has no Bluetooth"), true);
        return;
    }
    if (local.hostMode() == QBluetoothLocalDevice::HostPoweredOff) {
        setStatus(tr("Bluetooth is off: turn it on, then Refresh"), true);
        if (!m_paired.isEmpty()) {
            m_paired.clear();
            emit adaptersChanged();
        }
        return;
    }
    setStatus({});
#ifdef Q_OS_ANDROID
    m_paired = bondedDevices();
    emit adaptersChanged();
#else
    bool ok = false;
    m_paired = pairedClassicDevices(&ok);
    if (!ok) {
#ifdef Q_OS_LINUX
        setStatus(tr("The system's Bluetooth service can't be reached: is "
                     "BlueZ running?"),
                  true);
#else
        setStatus(tr("The system's Bluetooth service can't be reached"), true);
#endif
    }
    sortByName(m_paired);
    emit adaptersChanged();
#endif
}

void BluetoothDevices::scan()
{
    if (!m_off && bleScan() && !m_scanning && permitted(true, true, true)) {
        scanNow();
    }
}

void BluetoothDevices::scanNow()
{
    if (m_agent == nullptr) {
        m_agent = new QBluetoothDeviceDiscoveryAgent(this);
        m_agent->setLowEnergyDiscoveryTimeout(kScanMs);
        connect(
            m_agent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this](const QBluetoothDeviceInfo& info) {
                if (!(info.coreConfigurations() &
                      QBluetoothDeviceInfo::LowEnergyCoreConfiguration)) {
                    return;
                }
                const QString address = info.address().toString();
                for (const QVariant& v : std::as_const(m_scanned)) {
                    if (v.toMap().value(QStringLiteral("address")).toString() ==
                        address) {
                        return;
                    }
                }
                m_scanned.append(QVariantMap{
                    {QStringLiteral("name"), info.name()},
                    {QStringLiteral("address"), address},
                    {QStringLiteral("likely"), likelyAdapterName(info.name())},
                    {QStringLiteral("rssi"), info.rssi()},
                    {QStringLiteral("kind"), QStringLiteral("ble")}});
                emit adaptersChanged();
            });
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::finished, this,
                [this] {
                    setScanning(false);
                    setStatus(m_scanned.isEmpty()
                                  ? tr("The scan found no BLE adapters")
                                  : QString());
                });
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::canceled, this,
                [this] { setScanning(false); });
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this,
                [this](QBluetoothDeviceDiscoveryAgent::Error) {
                    setScanning(false);
                    setStatus(
                        tr("The scan failed: %1").arg(m_agent->errorString()),
                        true);
                });
    }
    m_scanned.clear();
    emit adaptersChanged();
    setStatus(tr("Looking for BLE adapters…"));
    setScanning(true);
    m_agent->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

QString BluetoothDevices::prepare(const QString& uri)
{
    const QString name = streamName(uri);
    if (name.isEmpty() || m_links.count(name) != 0) {
        return {};
    }
    if (m_off) {
        return noBluetooth(name);
    }
    if (!permitted(true, false)) {
        return tr("Havne needs permission to use Bluetooth: allow it, then "
                  "connect again");
    }
    const bool ble = name.startsWith(QLatin1String("ble:"));
    if (ble && !bleScan()) {
        return tr("%1: Bluetooth LE adapters open in the Android app; here, "
                  "pair a Classic adapter")
            .arg(name);
    }
#ifndef Q_OS_ANDROID
    // trap: Qt's socket crashes in its own service discovery with no adapter
    const QBluetoothLocalDevice local;
    if (!local.isValid()) {
        return tr("This device has no Bluetooth");
    }
    if (local.hostMode() == QBluetoothLocalDevice::HostPoweredOff) {
        return tr("Bluetooth is off: turn it on, then connect again");
    }
#endif
    const QString address = name.mid(name.indexOf(QLatin1Char(':')) + 1);
    auto* link = new BtLink(
        ble ? BtLink::Kind::LowEnergy : BtLink::Kind::Classic, address, this);
    QString refused = link->registerAs(name);
    if (!refused.isEmpty()) {
        delete link;
        return refused;
    }
    m_links[name] = link;
    return {};
}

#endif
