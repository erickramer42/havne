// File/layer: app/bluetoothdevices.cpp | Qt6 Core/Qml (+ Bluetooth on
//             Android), app layer, C++17
// Testing: QML: QmlTest.settings, QmlTest.phone (test_qml); BENCH

#include "bluetoothdevices.h"
#include "bridgeformats.h"
#include "sessionbridge.h"

#include <QJSEngine>
#include <QQmlEngine>
#include <QVariantMap>

#include <algorithm>

#ifdef APP_BLUETOOTH
#include "btstream.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QBluetoothLocalDevice>
#include <QCoreApplication>
#include <QPermissions>
#include <QTimer>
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
constexpr int kListMs = 3000;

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
        out.append(QVariantMap{{QStringLiteral("name"), name},
                               {QStringLiteral("address"), address},
                               {QStringLiteral("other"), other},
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

BluetoothDevices::BluetoothDevices(QObject* parent) : QObject(parent) {}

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
    return true;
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
#ifdef Q_OS_ANDROID
    return tr("Android's Bluetooth settings");
#else
    return tr("your system's Bluetooth settings");
#endif
}

QString BluetoothDevices::permission() const
{
#ifdef APP_BLUETOOTH
    return m_permission;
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
    const ecuio_uri_scheme_t scheme = BridgeFormats::uriScheme(uri);
    if (scheme.backend != ECUIO_BACKEND_ELM327) {
        return {};
    }
    QString port = uri.mid(static_cast<qsizetype>(scheme.prefix_len));
    const qsizetype q = port.indexOf(QLatin1Char('?'));
    if (q >= 0) {
        port.truncate(q);
    }
    if (port.startsWith(QLatin1String("bt:")) ||
        port.startsWith(QLatin1String("ble:"))) {
        return port;
    }
    return {};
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
    return tr("%1: Bluetooth links open in the Android app; on a computer, "
              "pair the adapter and connect to its serial port")
        .arg(name);
}

#else

// The refusal's message, and the button to Havne's page in Android's
// settings (needsSettings)
void BluetoothDevices::deniedStatus()
{
    // All three set before the one emit, so a binding never sees the
    // status with the button not yet shown
    m_status = tr("Allow Nearby devices for Havne: Android settings > Apps > "
                  "Havne > Permissions");
    m_statusWarns = true;
    m_needsSettings = true;
    emit statusChanged();
}

// Qt's answer as the permission property's word
static QString permissionWord(Qt::PermissionStatus status)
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

void BluetoothDevices::userRefresh()
{
    if (permitted(true, false, true)) {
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
    if (permitted(ask, false)) {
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
    listClassic();
#endif
}

#ifndef Q_OS_ANDROID
bool BluetoothDevices::linkInUse() const
{
    return std::any_of(m_links.cbegin(), m_links.cend(),
                       [](const auto& link) { return link.second->inUse(); });
}

void BluetoothDevices::listClassic()
{
    if ((m_pairedAgent != nullptr && m_pairedAgent->isActive()) ||
        linkInUse()) {
        return;
    }
    if (m_pairedAgent == nullptr) {
        m_local = new QBluetoothLocalDevice(this);
        m_pairedAgent = new QBluetoothDeviceDiscoveryAgent(this);
        connect(
            m_pairedAgent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered,
            this, [this](const QBluetoothDeviceInfo& info) {
                if (info.coreConfigurations() ==
                        QBluetoothDeviceInfo::LowEnergyCoreConfiguration ||
                    m_local->pairingStatus(info.address()) ==
                        QBluetoothLocalDevice::Unpaired) {
                    return;
                }
                const QString address = info.address().toString();
                for (const QVariant& v : std::as_const(m_classic)) {
                    if (v.toMap().value(QStringLiteral("address")).toString() ==
                        address) {
                        return;
                    }
                }
                const auto major = info.majorDeviceClass();
                const bool other =
                    major == QBluetoothDeviceInfo::AudioVideoDevice ||
                    major == QBluetoothDeviceInfo::WearableDevice ||
                    major == QBluetoothDeviceInfo::HealthDevice;
                m_classic.append(QVariantMap{
                    {QStringLiteral("name"), info.name()},
                    {QStringLiteral("address"), address},
                    {QStringLiteral("other"), other},
                    {QStringLiteral("kind"), QStringLiteral("bt")}});
            });
        connect(m_pairedAgent, &QBluetoothDeviceDiscoveryAgent::finished, this,
                &BluetoothDevices::publishClassic);
        connect(m_pairedAgent, &QBluetoothDeviceDiscoveryAgent::canceled, this,
                &BluetoothDevices::publishClassic);
        connect(m_pairedAgent, &QBluetoothDeviceDiscoveryAgent::errorOccurred,
                this, [this](QBluetoothDeviceDiscoveryAgent::Error) {
                    setStatus(tr("Listing the paired adapters failed: %1")
                                  .arg(m_pairedAgent->errorString()),
                              true);
                });
    }
    m_classic.clear();
    m_pairedAgent->start(QBluetoothDeviceDiscoveryAgent::ClassicMethod);
    QTimer::singleShot(kListMs, m_pairedAgent, [agent = m_pairedAgent] {
        if (agent->isActive()) {
            agent->stop();
        }
    });
}

void BluetoothDevices::publishClassic()
{
    sortByName(m_classic);
    m_paired = m_classic;
    emit adaptersChanged();
}
#endif

void BluetoothDevices::scan()
{
    if (bleScan() && !m_scanning && permitted(true, true, true)) {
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
    if (!permitted(true, false)) {
        return tr("Havne needs the Nearby devices permission to reach "
                  "Bluetooth adapters: allow it, then connect again");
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
    if (m_pairedAgent != nullptr && m_pairedAgent->isActive()) {
        m_pairedAgent->stop();
    }
#endif
    const QString address = name.mid(name.indexOf(QLatin1Char(':')) + 1);
    auto* link = new BtLink(
        ble ? BtLink::Kind::LowEnergy : BtLink::Kind::Classic, address, this);
    const QString refused = link->registerAs(name);
    if (!refused.isEmpty()) {
        delete link;
        return refused;
    }
    m_links[name] = link;
    return {};
}

#endif
