#pragma once

#include <QElapsedTimer>
#include <QtGlobal>
#include <functional>
#include <utility>

namespace traceview {

// The clock of every interval in the protocol layer: watchdogs, leases,
// retries, cooldowns. It never jumps when the system clock is corrected,
// which the wall clock does. Wall-clock time is only for what is shown or
// stamped on the wire. GUI thread only.
class MonotonicClock {
public:
    // Milliseconds since an arbitrary moment. Never near 0, which callers use
    // for "never".
    static qint64 nowMs() {
        return source() ? source()() : systemMs();
    }

    // Tests: takes the time from `now` instead; an empty function restores
    // the real clock.
    static void setSource(std::function<qint64()> now) {
        source() = std::move(now);
    }

private:
    static qint64 systemMs() {
        static const QElapsedTimer timer = [] {
            QElapsedTimer started;
            started.start();
            return started;
        }();
        constexpr qint64 kOriginMs = 24LL * 60 * 60 * 1000;
        return kOriginMs + timer.elapsed();
    }
    static std::function<qint64()>& source() {
        static std::function<qint64()> now;
        return now;
    }
};

}  // namespace traceview
