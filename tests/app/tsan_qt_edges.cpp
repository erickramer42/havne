// trap: Qt's kit is not instrumented, so these stand in front of Qt's own (calls from this program only) and mark its hand-offs between threads
#if defined(__SANITIZE_THREAD__) && defined(__linux__)

#include <QCoreApplication>
#include <QEvent>
#include <QObject>
#include <QRunnable>
#include <QThread>
#include <QThreadPool>

#include <dlfcn.h>

extern "C" {
void __tsan_acquire(void* addr);
void __tsan_release(void* addr);
void AnnotateIgnoreReadsBegin(const char* file, int line);
void AnnotateIgnoreReadsEnd(const char* file, int line);
void AnnotateIgnoreWritesBegin(const char* file, int line);
void AnnotateIgnoreWritesEnd(const char* file, int line);
}

namespace {

char g_everyQtQueuesLock;

template <typename Fn> Fn qtsOwn(const char* symbol)
{
    return reinterpret_cast<Fn>(dlsym(RTLD_NEXT, symbol));
}

bool onEventDelivered(void**)
{
    __tsan_acquire(&g_everyQtQueuesLock);
    return false;
}

const bool g_registered = QInternal::registerCallback(
    QInternal::EventNotifyCallback, onEventDelivered);

class PooledEdge : public QRunnable
{
public:
    explicit PooledEdge(QRunnable* task) : m_task(task) {}
    void run() override
    {
        __tsan_acquire(&g_everyQtQueuesLock);
        const bool owned = m_task->autoDelete();
        m_task->run();
        if (owned)
            delete m_task;
        __tsan_release(&g_everyQtQueuesLock);
    }

private:
    QRunnable* m_task;
};

}

bool QMetaObject::invokeMethodImpl(
    QObject* object, QtPrivate::QSlotObjectBase* slotObj,
    Qt::ConnectionType type, qsizetype parameterCount,
    const void* const* params, const char* const* names,
    const QtPrivate::QMetaTypeInterface* const* metaTypes)
{
    using Fn = bool (*)(QObject*, QtPrivate::QSlotObjectBase*,
                        Qt::ConnectionType, qsizetype, const void* const*,
                        const char* const*,
                        const QtPrivate::QMetaTypeInterface* const*);
    static const Fn own = qtsOwn<Fn>(
        "_ZN11QMetaObject16invokeMethodImplEP7QObjectPN9QtPrivate15QSlotObject"
        "BaseEN2Qt14ConnectionTypeExPKPKvPKPKcPKPKNS2_18QMetaTypeInterfaceE");
    __tsan_release(&g_everyQtQueuesLock);
    const bool runsLaterOnTheReceiversThread =
        type == Qt::QueuedConnection ||
        (type == Qt::AutoConnection && object &&
         object->thread() != QThread::currentThread());
    if (!runsLaterOnTheReceiversThread)
        return own(object, slotObj, type, parameterCount, params, names,
                   metaTypes);
    // trap: Qt allocates the event and grows the receiver's queue under a lock ThreadSanitizer can't see
    AnnotateIgnoreReadsBegin(__FILE__, __LINE__);
    AnnotateIgnoreWritesBegin(__FILE__, __LINE__);
    const bool posted = own(object, slotObj, type, parameterCount, params,
                            names, metaTypes);
    AnnotateIgnoreWritesEnd(__FILE__, __LINE__);
    AnnotateIgnoreReadsEnd(__FILE__, __LINE__);
    return posted;
}

void QMetaObject::activate(QObject* sender, const QMetaObject* m,
                           int local_signal_index, void** argv)
{
    using Fn = void (*)(QObject*, const QMetaObject*, int, void**);
    static const Fn own =
        qtsOwn<Fn>("_ZN11QMetaObject8activateEP7QObjectPKS_iPPv");
    __tsan_release(&g_everyQtQueuesLock);
    own(sender, m, local_signal_index, argv);
}

void QThreadPool::start(QRunnable* runnable, int priority)
{
    using Fn = void (*)(QThreadPool*, QRunnable*, int);
    static const Fn own = qtsOwn<Fn>("_ZN11QThreadPool5startEP9QRunnablei");
    __tsan_release(&g_everyQtQueuesLock);
    own(this, new PooledEdge(runnable), priority);
}

#endif
