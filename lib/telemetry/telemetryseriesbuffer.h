#pragma once

#include <QVector>
#include <QtGlobal>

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

    // The values, from a cache rebuilt only after a change: charts call this
    // per series every frame. A copy is a refcount bump; do not keep it past
    // the frame (a later append() would detach it).
    const QVector<double>& values() const;

private:
    void trim();

    int m_capacity = 0;
    QVector<Sample> m_samples;
    // Mutable: rebuilding the cache is a representation change values()
    // may need to make, and it does not change what this buffer holds.
    mutable QVector<double> m_valuesCache;
    mutable bool m_valuesDirty = true;
};

}  // namespace traceview
