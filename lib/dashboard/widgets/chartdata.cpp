#include "chartdata.h"

#include <QJsonArray>
#include <QMap>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace traceview {

namespace {

ChartSeriesStyle seriesStyleFromId(const QString& id) {
    static const QMap<QString, ChartSeriesStyle> kMap = {
        {"solid", ChartSeriesStyle::Solid},   {"dashed", ChartSeriesStyle::Dashed},
        {"dotted", ChartSeriesStyle::Dotted}, {"dashdot", ChartSeriesStyle::DashDot},
        {"cross", ChartSeriesStyle::Cross},   {"asterisk", ChartSeriesStyle::Asterisk},
    };
    return kMap.value(id, ChartSeriesStyle::Solid);
}

ChartSeriesConfig parseSeriesConfig(const QJsonObject& json) {
    ChartSeriesConfig series;
    series.name = json.value("name").toString();
    series.fieldId = quint16(qBound(0, json.value("fieldId").toInt(0), 65535));
    const QColor color(json.value("color").toString("#3B82F6"));
    series.color = color.isValid() ? color : QColor("#3B82F6");
    series.style = seriesStyleFromId(json.value("style").toString("solid"));
    series.unit = json.value("unit").toString();
    series.declaredMin = json.value("min").toDouble(qQNaN());
    series.declaredMax = json.value("max").toDouble(qQNaN());
    return series;
}

quint32 parseSourceId(const QJsonObject& json) {
    return quint32(json.value("sourceId").toString("0").toULongLong(nullptr, 0));
}

quint16 parseTopicId(const QJsonObject& json) {
    return quint16(qBound(0, json.value("topicId").toString("0").toInt(nullptr, 0), 65535));
}

}  // namespace

QString chartLineInterpolationId(ChartLineInterpolation mode) {
    switch (mode) {
        case ChartLineInterpolation::ZeroOrderHold:
            return QStringLiteral("zoh");
        case ChartLineInterpolation::Stem:
            return QStringLiteral("stem");
        case ChartLineInterpolation::None:
            return QStringLiteral("none");
        default:
            return QStringLiteral("linear");
    }
}

ChartLineInterpolation chartLineInterpolationFromId(const QString& id) {
    static const QMap<QString, ChartLineInterpolation> kMap = {
        {"linear", ChartLineInterpolation::Linear},
        {"zoh", ChartLineInterpolation::ZeroOrderHold},
        {"stem", ChartLineInterpolation::Stem},
        {"none", ChartLineInterpolation::None},
    };
    return kMap.value(id, ChartLineInterpolation::Linear);
}

ChartConfig parseChartConfig(const QJsonObject& json) {
    ChartConfig config;
    config.deviceId = json.value("deviceId").toString();
    config.sourceId = parseSourceId(json);
    config.topicId = parseTopicId(json);

    const QJsonObject xAxis = json.value("xAxis").toObject();
    config.xAxisMode = xAxis.value("mode").toString("samples") == "time" ? ChartXAxisMode::Time
                                                                         : ChartXAxisMode::Samples;
    config.sampleTimeMs = xAxis.value("sampleTimeMs").toDouble(100.0);
    config.xLimit = xAxis.value("limit").toInt(500);

    const QJsonObject yAxis = json.value("yAxis").toObject();
    config.yAxisMode = yAxis.value("mode").toString("auto") == "fixed" ? ChartYAxisMode::Fixed
                                                                       : ChartYAxisMode::Auto;
    config.yMin = yAxis.value("min").toDouble(0.0);
    config.yMax = yAxis.value("max").toDouble(100.0);
    config.yUnit = yAxis.value("unit").toString();
    config.autoAxis = yAxis.value("autoAxis").toBool(false);
    config.showGrid = yAxis.value("grid").toBool(true);
    config.decimals = yAxis.value("decimals").toInt(0);

    for (const QJsonValue& value : json.value("series").toArray()) {
        config.series.append(parseSeriesConfig(value.toObject()));
    }
    return config;
}

SeriesStatistics seriesStatistics(const QVector<double>& values, int first, int last,
                                  bool withMedian) {
    SeriesStatistics stats;
    first = qMax(0, first);
    last = qMin(int(values.size()) - 1, last);
    if (first > last) {
        return stats;
    }
    // One pass for everything but the median: this runs per series on every
    // repaint while the info row is shown, so no copy or sort unless the
    // median is actually on screen.
    double sum = 0.0;
    double sumSq = 0.0;
    for (int i = first; i <= last; ++i) {
        const double value = values[i];
        if (!std::isfinite(value)) {
            continue;
        }
        stats.min = stats.count == 0 ? value : qMin(stats.min, value);
        stats.max = stats.count == 0 ? value : qMax(stats.max, value);
        ++stats.count;
        sum += value;
        sumSq += value * value;
    }
    if (stats.count == 0) {
        return stats;
    }
    stats.mean = sum / stats.count;
    stats.rms = std::sqrt(sumSq / stats.count);
    stats.peak = qMax(qAbs(stats.min), qAbs(stats.max));
    if (withMedian) {
        QVector<double> scratch;
        scratch.reserve(stats.count);
        std::copy_if(values.cbegin() + first, values.cbegin() + last + 1,
                     std::back_inserter(scratch), [](double value) { return std::isfinite(value); });
        const int middle = stats.count / 2;
        std::nth_element(scratch.begin(), scratch.begin() + middle, scratch.end());
        stats.median = scratch[middle];
        if (stats.count % 2 == 0) {
            // The lower middle is the largest value left of `middle` after
            // nth_element's partition.
            const double lower = *std::max_element(scratch.cbegin(), scratch.cbegin() + middle);
            stats.median = (lower + stats.median) / 2.0;
        }
    }
    return stats;
}

QVector<int> denseColumnSamples(const QVector<double>& values, qreal right, qreal step) {
    QVector<int> kept;
    if (step <= 0.0 || step >= 0.5 || values.size() < 8) {
        return kept;
    }
    const int last = values.size() - 1;
    kept.reserve((int(step * last) + 2) * 4);
    auto columnOf = [&](int i) { return qFloor(right - step * (last - i)); };
    int i = 0;
    int nextColumn = columnOf(0);
    while (i <= last) {
        const int column = nextColumn;
        const int first = i;
        // The first finite sample seeds both extremes: NaN never compares, so
        // starting from one would hide the whole column. A gap is still kept
        // when it is the column's first or last sample.
        int low = -1;
        int high = -1;
        while (i <= last && nextColumn == column) {
            if (std::isfinite(values[i])) {
                if (low < 0 || values[i] < values[low]) {
                    low = i;
                }
                if (high < 0 || values[i] > values[high]) {
                    high = i;
                }
            }
            ++i;
            nextColumn = columnOf(i);
        }
        const int end = i - 1;
        if (low < 0) {
            low = high = first;
        }
        const int a = qMin(low, high);
        const int b = qMax(low, high);
        for (const int index : {first, a, b, end}) {
            if (kept.isEmpty() || kept.last() != index) {
                kept.append(index);
            }
        }
    }
    return kept;
}

int chartBufferCapacity(const ChartConfig& config) {
    if (config.xAxisMode == ChartXAxisMode::Time) {
        const double sampleTimeMs = qMax(0.001, config.sampleTimeMs);
        const qint64 samples = qint64(std::ceil((qMax(1, config.xLimit) * 1000.0) / sampleTimeMs));
        return int(qBound(qint64(1), samples, qint64(1'000'000)));
    }
    return qBound(1, config.xLimit, 1'000'000);
}

QVector<TelemetrySeriesBuffer> resizeChartBuffers(const QVector<TelemetrySeriesBuffer>& previous,
                                                  const ChartConfig& previousConfig,
                                                  const ChartConfig& config) {
    QVector<TelemetrySeriesBuffer> result(config.series.size());
    const QVector<int> matches = matchingSeries(previousConfig, config);
    for (int i = 0; i < result.size(); ++i) {
        if (matches[i] >= 0 && matches[i] < previous.size()) {
            result[i] = previous[matches[i]];
        }
    }

    const int capacity = chartBufferCapacity(config);
    for (TelemetrySeriesBuffer& buffer : result) {
        buffer.setCapacity(capacity);
    }
    return result;
}

void appendFieldSample(QVector<TelemetrySeriesBuffer>& buffers, const ChartConfig& config,
                       quint16 fieldId, quint64 timestampUs, double value) {
    for (int i = 0; i < config.series.size() && i < buffers.size(); ++i) {
        if (config.series[i].fieldId == fieldId) {
            buffers[i].append(timestampUs, value);
        }
    }
}

QVector<ChartAxisGroup> chartAxisGroups(const ChartConfig& config) {
    QVector<ChartAxisGroup> groups;
    for (int i = 0; i < config.series.size(); ++i) {
        const QString& unit = config.series[i].unit;
        int groupIndex = -1;
        for (int g = 0; g < groups.size(); ++g) {
            if (groups[g].unit == unit) {
                groupIndex = g;
                break;
            }
        }
        if (groupIndex < 0) {
            groupIndex = groups.size();
            groups.append({unit, {}});
        }
        groups[groupIndex].seriesIndices.append(i);
    }
    return groups;
}

GaugeSeriesConfig parseGaugeSeriesConfig(const QJsonObject& json) {
    GaugeSeriesConfig series;
    series.name = json.value("name").toString();
    series.fieldId = quint16(qBound(0, json.value("fieldId").toInt(0), 65535));
    const QColor color(json.value("color").toString("#3B82F6"));
    series.color = color.isValid() ? color : QColor("#3B82F6");
    return series;
}

GaugeConfig parseGaugeConfig(const QJsonObject& json) {
    GaugeConfig config;
    config.deviceId = json.value("deviceId").toString();
    config.sourceId = parseSourceId(json);
    config.topicId = parseTopicId(json);
    config.min = json.value("min").toDouble(0.0);
    config.max = json.value("max").toDouble(100.0);
    config.unit = json.value("unit").toString();
    config.decimals = json.value("decimals").toInt(0);

    if (json.contains("series")) {
        for (const QJsonValue& value : json.value("series").toArray()) {
            config.series.append(parseGaugeSeriesConfig(value.toObject()));
        }
    } else if (json.contains("fieldId")) {
        // Pre-multi-ring save: a bare top-level fieldId instead of a series
        // array. Migrated in-memory to a single unnamed default-colored ring.
        GaugeSeriesConfig legacy;
        legacy.fieldId = quint16(qBound(0, json.value("fieldId").toInt(0), 65535));
        config.series.append(legacy);
    } else {
        // Never configured at all (freshly added widget, config still the
        // default empty object) -- default to one ring so a brand-new gauge
        // still shows a placeholder track instead of a blank widget, same as
        // before multi-ring support existed.
        config.series.append(GaugeSeriesConfig());
    }
    return config;
}

}  // namespace traceview
