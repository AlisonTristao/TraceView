#include "telemetry/telemetryseriesbuffer.h"

#include <cmath>

namespace traceview {

namespace {

void extend(TelemetrySeriesBuffer::Span& span, double value) {
    if (!std::isfinite(value)) {
        return;
    }
    // Negated, so the first value replaces the initial NaN.
    if (!(value >= span.lo)) {
        span.lo = value;
    }
    if (!(value <= span.hi)) {
        span.hi = value;
    }
}

}  // namespace

void TelemetrySeriesBuffer::setCapacity(int capacity) {
    m_capacity = qMax(0, capacity);
    trim();
}

void TelemetrySeriesBuffer::append(quint64 timestampUs, double value) {
    m_samples.append({timestampUs, value});
    if (!m_valuesDirty) {
        m_valuesCache.append(value);
    }
    if (!m_spanDirty) {
        extend(m_span, value);
    }
    trim();
}

void TelemetrySeriesBuffer::clear() {
    m_samples.clear();
    m_valuesDirty = true;
    m_spanDirty = true;
}

const QVector<double>& TelemetrySeriesBuffer::values() const {
    if (!m_valuesDirty) {
        return m_valuesCache;
    }
    m_valuesCache.resize(m_samples.size());
    for (int i = 0; i < m_samples.size(); ++i) {
        m_valuesCache[i] = m_samples.at(i).value;
    }
    m_valuesDirty = false;
    return m_valuesCache;
}

TelemetrySeriesBuffer::Span TelemetrySeriesBuffer::finiteSpan() const {
    if (m_spanDirty) {
        m_span = Span{};
        for (const Sample& sample : m_samples) {
            extend(m_span, sample.value);
        }
        m_spanDirty = false;
    }
    return m_span;
}

TelemetrySeriesBuffer::Timing TelemetrySeriesBuffer::timing() const {
    const int last = int(m_samples.size()) - 1;
    if (last < 1) {
        return {};
    }
    int first = 0;
    if (m_samples[last].timestampUs < m_samples[0].timestampUs) {
        first = last;
        while (m_samples[first - 1].timestampUs <= m_samples[first].timestampUs) {
            --first;
        }
    }
    Timing timing;
    timing.spanSeconds = (m_samples[last].timestampUs - m_samples[first].timestampUs) / 1e6;
    timing.rateHz = timing.spanSeconds > 0.0 ? (last - first) / timing.spanSeconds : 0.0;
    return timing;
}

void TelemetrySeriesBuffer::trim() {
    if (m_capacity <= 0) {
        return;
    }
    const int excess = m_samples.size() - m_capacity;
    if (excess <= 0) {
        return;
    }
    for (int i = 0; i < excess && !m_spanDirty; ++i) {
        const double value = m_samples.at(i).value;
        m_spanDirty = value == m_span.lo || value == m_span.hi;
    }
    // One removal: setCapacity() may shrink by thousands.
    m_samples.remove(0, excess);
    if (!m_valuesDirty) {
        m_valuesCache.remove(0, excess);
    }
}

}  // namespace traceview
