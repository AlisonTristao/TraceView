#pragma once

#include <QVector>
#include <QtGlobal>
#include <QtNumeric>

namespace traceview {

// Bounded (timestamp_us, value) history of one field. values() for a
// Samples axis, samples() for a Time axis. Pure data.
//
// A plain QVector trimmed from the front on purpose: Qt 6 keeps free space
// at both ends, so front removal is O(1) (~33 ns per append, measured). A
// hand-rolled ring benchmarked slower.
class TelemetrySeriesBuffer {
public:
    struct Sample {
        quint64 timestampUs = 0;
        double value = 0.0;
    };

    // 0 means unbounded -- not recommended for a live feed, but a safe
    // default before a widget's config has set a real capacity.
    void setCapacity(int capacity);
    int capacity() const {
        return m_capacity;
    }

    // Trims the oldest samples to stay within capacity().
    void append(quint64 timestampUs, double value);
    void clear();

    const QVector<Sample>& samples() const {
        return m_samples;
    }

    // The values: charts call this per series every frame, so once read they
    // are kept in step by append() instead of copied again. A copy is a
    // refcount bump; do not keep it past the frame (a later append() would
    // detach it).
    const QVector<double>& values() const;

    // Smallest and largest finite value, NaN when there is none. Kept in step
    // by append() too; the window is scanned again only after one of the
    // extremes leaves it.
    struct Span {
        double lo = qQNaN();
        double hi = qQNaN();
    };
    Span finiteSpan() const;

    // Time covered by the newest samples and their mean rate, 0 with fewer
    // than two. A device that restarted counts its timestamps from zero
    // again: only what came after the restart is measured.
    struct Timing {
        double spanSeconds = 0.0;
        double rateHz = 0.0;
    };
    Timing timing() const;

private:
    void trim();

    int m_capacity = 0;
    QVector<Sample> m_samples;
    // Mutable: rebuilding a cache is a representation change a read may need
    // to make, and it does not change what this buffer holds. A buffer nobody
    // reads (retained history) stays dirty and pays nothing per sample.
    mutable QVector<double> m_valuesCache;
    mutable bool m_valuesDirty = true;
    mutable Span m_span;
    mutable bool m_spanDirty = true;
};

}  // namespace traceview
