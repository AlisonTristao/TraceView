#pragma once

#include <QMutex>
#include <QThread>
#include <QVector>
#include <QWaitCondition>
#include <chrono>
#include <memory>

class QJSEngine;

namespace traceview {

// Interrupts a device script call that runs too long: scripts run on the GUI
// thread, so an endless loop in one would freeze the app. One thread serves
// every DiagramScriptRuntime; it sleeps while no script is being called and
// otherwise only polls, so a call costs two uncontended locks.
class ScriptWatchdog : public QThread {
public:
    static constexpr int kCallLimitMs = 2000;

    // The running watchdog, started for its first holder and ended (joined)
    // with its last one. GUI thread only.
    static std::shared_ptr<ScriptWatchdog> shared();
    ~ScriptWatchdog() override;

    // Brackets one call into `engine`, which must outlive the pair. Calls
    // nest. end() is true when the call was interrupted: the engine is then
    // of no further use.
    void begin(QJSEngine* engine);
    bool end();

protected:
    void run() override;

private:
    using Clock = std::chrono::steady_clock;

    struct Call {
        QJSEngine* engine;
        Clock::time_point deadline;
        bool interrupted;
    };

    ScriptWatchdog() = default;

    QMutex m_mutex;  // guards everything below
    QWaitCondition m_wake;
    QVector<Call> m_calls;
    bool m_calledSincePoll = false;
    bool m_sleeping = false;
    bool m_quit = false;
};

}  // namespace traceview
