#pragma once

#include <QByteArray>
#include <QColor>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QtGlobal>
#include <QtMath>

#include "telemetry/telemetryseriesbuffer.h"

namespace traceview {

// Pure chart/gauge config and buffer logic, for tests/test_chartdata.cpp.
// Mirrors the JSON of ChartConfigEditor/GaugeConfigEditor. A series binds
// to (sourceId, topicId, fieldId) (TELEMETRY.md section 8).

enum class ChartXAxisMode { Samples, Time };
enum class ChartYAxisMode { Auto, Fixed };
enum class ChartSeriesStyle { Solid, Dashed, Dotted, DashDot, Cross, Asterisk };

// How a line chart joins samples, chart-wide, from the gear menu (stored in
// the view state, not ChartConfig; ids via chartLineInterpolationId()).
//   Linear         -- straight line between consecutive samples (default).
//   ZeroOrderHold   -- step/staircase: holds each sample's value flat until
//                      the next one arrives, then jumps -- how a DAC would
//                      actually replay a sampled signal.
//   Stem            -- a vertical "lollipop" from the zero baseline up to
//                      each sample, no connecting line between samples.
//   None            -- a small dot per sample, no connecting line and no
//                      baseline stem either.
enum class ChartLineInterpolation { Linear, ZeroOrderHold, Stem, None };

// Round-trips ChartLineInterpolation through the "linear"/"zoh"/"stem"/"none"
// id strings DashboardWidget::lineInterpolation()/setLineInterpolation() (and
// the gear menu's combo box, dashboardcell.cpp) traffic in. FromId() falls
// back to Linear for any unrecognized id, same as seriesStyleFromId() falling
// back to Solid.
QString chartLineInterpolationId(ChartLineInterpolation mode);
ChartLineInterpolation chartLineInterpolationFromId(const QString& id);

struct ChartSeriesConfig {
    QString name;
    quint16 fieldId = 0;  // binds to a TelemetryFieldSchema::fieldId within
                          // (sourceId, topicId) below.
    QColor color = QColor("#3B82F6");
    ChartSeriesStyle style = ChartSeriesStyle::Solid;
    // Copy of the field's catalog unit, so series group by unit without a
    // catalog lookup. Empty when unknown.
    QString unit;
    // Copy of the field's declared range, which Auto range prefers to the
    // buffered data. NaN = not declared.
    double declaredMin = qQNaN();
    double declaredMax = qQNaN();
};

struct ChartConfig {
    QString deviceId;      // the project Device this chart reads from
    quint32 sourceId = 0;  // BTP source_id this chart reads from
    quint16 topicId = 0;   // BTP topic_id (TELEMETRY.md section 2) this
                           // chart's series are fields of

    ChartXAxisMode xAxisMode = ChartXAxisMode::Samples;
    double sampleTimeMs = 100.0;
    int xLimit = 500;

    ChartYAxisMode yAxisMode = ChartYAxisMode::Auto;
    double yMin = 0.0;
    double yMax = 100.0;
    QString yUnit;
    // One auto-ranged stacked Y axis per unit (chartAxisGroups()); the
    // y* fields above are then ignored.
    bool autoAxis = false;
    bool showGrid = true;
    // Fixed decimals for every value label, so their width does not change
    // from frame to frame.
    int decimals = 0;

    QVector<ChartSeriesConfig> series;
};

// Parses a ChartConfigEditor JSON config; missing fields fall back to the
// same defaults ChartConfigEditor::setConfig() uses, so an empty/default
// QJsonObject (a freshly-inserted item with no edits yet) behaves the same
// as what the properties panel would show.
ChartConfig parseChartConfig(const QJsonObject& json);

// How many samples of history a series buffer should retain: `xLimit`
// directly in Samples mode, or the number of samples spanning `xLimit`
// seconds at `sampleTimeMs` in Time mode. Always >= 1.
int chartBufferCapacity(const ChartConfig& config);

// Statistics of one series over values[first..last] (inclusive, clamped to
// the vector), for the info row. count == 0 when the span holds nothing.
struct SeriesStatistics {
    int count = 0;
    double min = 0.0;
    double max = 0.0;
    double mean = 0.0;
    double median = 0.0;  // the middle value, or the mean of the two middle ones
    double rms = 0.0;
    double peak = 0.0;  // largest |value|
    double peakToPeak() const {
        return max - min;
    }
};
// Statistics over the finite values of values[first..last] (clamped); a NaN or
// infinite sample is a gap, not a reading. `withMedian` = false skips the only
// O(n) copy + selection, leaving median at 0.
SeriesStatistics seriesStatistics(const QVector<double>& values, int first, int last,
                                  bool withMedian = true);

// When a series packs more than two samples into each pixel column (a long
// time axis at a high rate), drawing every sample only overdraws the same
// pixels: 60k points over 400 px is 150 per column. Keeps, per column, the
// first, lowest, highest and last sample in their original order (the "M4"
// reduction) -- the polyline through them covers exactly the pixels the full
// one would, at most four points per column. Empty when not that dense. The
// newest sample is at x = `right`, each older one `step` pixels before it.
QVector<int> denseColumnSamples(const QVector<double>& values, qreal right, qreal step);

// One buffer per series of `config`, trimmed to chartBufferCapacity(). A
// series that still reads the same field as one in `previousConfig` (see
// matchingSeries()) keeps its data; one bound to another field starts empty.
QVector<TelemetrySeriesBuffer> resizeChartBuffers(const QVector<TelemetrySeriesBuffer>& previous,
                                                  const ChartConfig& previousConfig,
                                                  const ChartConfig& config);

// Appends (timestampUs, value) to every series buffer in `buffers` whose
// config.series[i].fieldId == fieldId (usually zero or one, but nothing
// stops two series from plotting the same field differently styled), each
// trimmed to chartBufferCapacity(config). A no-op if no series binds to
// `fieldId`.
void appendFieldSample(QVector<TelemetrySeriesBuffer>& buffers, const ChartConfig& config,
                       quint16 fieldId, quint64 timestampUs, double value);

// One Y-axis group under ChartConfig::autoAxis: every series sharing the
// same ChartSeriesConfig::unit gets plotted against, and scaled by, one
// shared axis. `unit` is the group's key ("" is a valid group -- fields with
// no resolved unit); `seriesIndices` are indices into ChartConfig::series, in
// the order those series appear in the config.
struct ChartAxisGroup {
    QString unit;
    QVector<int> seriesIndices;
};

// Series grouped by unit in first-appearance order (also the axis stacking
// order; group 0 is innermost).
QVector<ChartAxisGroup> chartAxisGroups(const ChartConfig& config);

// One ring of a (possibly multi-ring) gauge: which field it tracks and the
// color its track/pointer are painted in. Mirrors ChartSeriesConfig's shape
// minus `style` -- an arc has nothing analogous to a line dash pattern.
struct GaugeSeriesConfig {
    QString name;
    quint16 fieldId = 0;  // binds to a TelemetryFieldSchema::fieldId within
                          // (sourceId, topicId) below.
    QColor color = QColor("#3B82F6");
};

// GaugeConfigEditor's JSON: one topic, a range/unit/decimals shared by every
// ring, and per ring a field and colour. No history.
struct GaugeConfig {
    QString deviceId;
    quint32 sourceId = 0;
    quint16 topicId = 0;
    double min = 0.0;
    double max = 100.0;
    QString unit;
    int decimals = 0;
    QVector<GaugeSeriesConfig> series;
};

// For every series of `next` (a ChartConfig or GaugeConfig), the index of a
// series of `previous` reading the same field of the same device and topic, or
// -1. The one at the same row wins when several do. What a widget has
// collected for a field stays valid only under this match: a name or colour
// edit and a reorder keep it, a new field, topic or device does not.
template <typename Config>
QVector<int> matchingSeries(const Config& previous, const Config& next) {
    QVector<int> matches(next.series.size(), -1);
    if (previous.deviceId != next.deviceId || previous.sourceId != next.sourceId ||
        previous.topicId != next.topicId) {
        return matches;
    }
    for (int i = 0; i < next.series.size(); ++i) {
        for (int j = 0; j < previous.series.size(); ++j) {
            if (previous.series[j].fieldId == next.series[i].fieldId &&
                (matches[i] < 0 || i == j)) {
                matches[i] = j;
            }
        }
    }
    return matches;
}

// Missing fields take the editor's defaults. A top-level "fieldId" without
// "series" (older files) becomes one ring.
GaugeConfig parseGaugeConfig(const QJsonObject& json);

}  // namespace traceview
