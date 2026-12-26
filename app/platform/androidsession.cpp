// File/layer: app/platform/androidsession.cpp | Qt6 Core, app layer, C++17; built on
//             Android only
// Testing: CI's android-build compiles it; BENCH and Vehicle on the phone
//          (ADR-0029)

#include "androidsession.h"
#include "bluetooth/adapterrelay.h"
#include "bridge/bridgeformats.h"
#include "bridge/sessionbridge.h"

#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>

namespace {

constexpr const char* kService = "io/github/erickramer42/havne/SessionService";

QJniObject appContext()
{
    return QNativeInterface::QAndroidApplication::context();
}

} // namespace

AndroidSession::AndroidSession(SessionBridge* bridge, AdapterRelay* relay,
                               QObject* parent)
    : QObject(parent), m_bridge(bridge), m_relay(relay)
{
    connect(relay, &AdapterRelay::runningChanged, this,
            &AndroidSession::update);
    connect(bridge, &SessionBridge::connectedChanged, this,
            &AndroidSession::update);
    connect(bridge, &SessionBridge::currentUriChanged, this,
            &AndroidSession::update);
    connect(bridge, &SessionBridge::recordingStateChanged, this,
            &AndroidSession::update);
    connect(bridge, &SessionBridge::keepAwakeChanged, this,
            &AndroidSession::update);
}

AndroidSession::~AndroidSession()
{
    stop();
}

void AndroidSession::update()
{
    const uint32_t backend =
        BridgeFormats::uriScheme(m_bridge->currentUri()).backend;
    const bool adapter =
        m_bridge->connected() && (backend == ECUIO_BACKEND_ELM327 ||
                                  backend == ECUIO_BACKEND_DVI);
    const bool relaying = m_relay->running();
    if (!adapter && !relaying) {
        stop();
        return;
    }
    const QString text = SessionBridge::sessionNotice(
        relaying, m_relay->adapterUri(), m_bridge->uriLabel(),
        m_bridge->recordingActive());
    const bool hold = relaying || m_bridge->keepAwake();
    if (text == m_shown && hold == m_held) {
        return;
    }
    const QJniObject context = appContext();
    if (m_shown.isEmpty()) {
        QJniObject::callStaticMethod<void>(kService, "askToNotifyOnce",
                                           "(Landroid/content/Context;)V",
                                           context.object());
    }
    QJniObject::callStaticMethod<void>(
        kService, "start", "(Landroid/content/Context;Ljava/lang/String;Z)V",
        context.object(), QJniObject::fromString(text).object<jstring>(),
        static_cast<jboolean>(hold));
    m_shown = text;
    m_held = hold;
}

void AndroidSession::stop()
{
    if (m_shown.isEmpty()) {
        return;
    }
    QJniObject::callStaticMethod<void>(kService, "stop",
                                       "(Landroid/content/Context;)V",
                                       appContext().object());
    m_shown.clear();
}
