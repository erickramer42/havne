#include "consentflow.h"

#include <QMetaObject>

#include <utility>

void ConsentFlow::log(const QString& line)
{
    if (m_log) {
        m_log(line);
    }
}

bool ConsentFlow::post(std::function<void()> job, bool counted)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stop) {
            return false;
        }
        m_jobs.push_back(std::move(job));
        if (!m_worker.joinable()) {
            m_worker = std::thread([this]() { work(); });
        }
    }
    m_cv.notify_all();
    if (counted && m_jobsOut++ == 0) {
        emit busyChanged();
    }
    return true;
}

void ConsentFlow::runJob(std::function<QVariantMap()> job,
                         std::function<void(const QVariantMap&)> done)
{
    post(
        [this, job = std::move(job), done = std::move(done)]() {
            const QVariantMap r = job();
            QMetaObject::invokeMethod(
                this, [done, r]() { done(r); }, Qt::QueuedConnection);
        },
        false);
}

void ConsentFlow::jobDone()
{
    if (m_jobsOut > 0 && --m_jobsOut == 0) {
        emit busyChanged();
    }
}

void ConsentFlow::work()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    for (;;) {
        m_cv.wait(lock, [this]() { return m_stop || !m_jobs.empty(); });
        if (m_jobs.empty()) {
            return;
        }
        std::function<void()> job = std::move(m_jobs.front());
        m_jobs.pop_front();
        m_running = true;
        lock.unlock();
        job();
        lock.lock();
        m_running = false;
        m_cv.notify_all();
    }
}

void ConsentFlow::drain()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_cv.wait(lock, [this]() { return m_jobs.empty() && !m_running; });
}

void ConsentFlow::join()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}
