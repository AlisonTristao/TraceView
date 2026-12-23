#include "scriptwatchdog.h"

#include <QJSEngine>
#include <QMutexLocker>

namespace traceview {

namespace {
using Clock = std::chrono::steady_clock;

constexpr int kPollMs = 100;
}  // namespace

std::shared_ptr<ScriptWatchdog> ScriptWatchdog::shared() {
    static std::weak_ptr<ScriptWatchdog> s_current;
    std::shared_ptr<ScriptWatchdog> watchdog = s_current.lock();
    if (!watchdog) {
        watchdog.reset(new ScriptWatchdog);
        watchdog->start();
        s_current = watchdog;
    }
    return watchdog;
}

ScriptWatchdog::~ScriptWatchdog() {
    {
        QMutexLocker lock(&m_mutex);
        m_quit = true;
        m_wake.wakeAll();
    }
    wait();
}

void ScriptWatchdog::begin(QJSEngine* engine) {
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(kCallLimitMs);
    QMutexLocker lock(&m_mutex);
    m_calls.append({engine, deadline, false});
    m_calledSincePoll = true;
    if (m_sleeping) {
        m_sleeping = false;
        m_wake.wakeAll();
    }
}

bool ScriptWatchdog::end() {
    QMutexLocker lock(&m_mutex);
    return m_calls.takeLast().interrupted;
}

void ScriptWatchdog::run() {
    QMutexLocker lock(&m_mutex);
    while (!m_quit) {
        if (m_calls.isEmpty() && !m_calledSincePoll) {
            m_sleeping = true;
            m_wake.wait(&m_mutex);
            continue;
        }
        m_calledSincePoll = false;
        m_wake.wait(&m_mutex, kPollMs);
        const Clock::time_point now = Clock::now();
        for (Call& call : m_calls) {
            if (!call.interrupted && now >= call.deadline) {
                call.interrupted = true;
                call.engine->setInterrupted(true);
            }
        }
    }
}

}  // namespace traceview
