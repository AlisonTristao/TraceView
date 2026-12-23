#include <QJsonArray>
#include <QJsonObject>
#include <QtMath>
#include <QtTest>
#include <algorithm>

#include "dashboard/widgets/chartdata.h"

using traceview::appendFieldSample;
using traceview::chartAxisGroups;
using traceview::ChartAxisGroup;
using traceview::chartBufferCapacity;
using traceview::ChartConfig;
using traceview::ChartSeriesStyle;
using traceview::ChartXAxisMode;
using traceview::ChartYAxisMode;
using traceview::GaugeConfig;
using traceview::parseChartConfig;
using traceview::parseGaugeConfig;
using traceview::denseColumnSamples;
using traceview::resizeChartBuffers;
using traceview::SeriesStatistics;
using traceview::seriesStatistics;
using traceview::TelemetrySeriesBuffer;

namespace {

QJsonObject seriesJson(int fieldId, const QString& style = "solid",
                       const QString& unit = QString()) {
    QJsonObject series;
    series["fieldId"] = fieldId;
    series["style"] = style;
    if (!unit.isEmpty()) {
        series["unit"] = unit;
    }
    return series;
}

ChartConfig configWithFields(const QVector<int>& fieldIds) {
    QJsonObject json;
    QJsonArray series;
    for (int fieldId : fieldIds) {
        series.append(seriesJson(fieldId));
    }
    json["series"] = series;
    return parseChartConfig(json);
}

// One series per entry in `units`, fieldId 1..N in order -- just enough for
// chartAxisGroups() to have something to group by unit.
ChartConfig configWithUnits(const QVector<QString>& units) {
    QJsonObject json;
    QJsonArray series;
    for (int i = 0; i < units.size(); ++i) {
        series.append(seriesJson(i + 1, "solid", units[i]));
    }
    json["series"] = series;
    return parseChartConfig(json);
}

class TestChartData : public QObject {
    Q_OBJECT

private slots:
    void parsesDefaultsFromEmptyConfig();
    void parsesExplicitConfig();
    void parsesSeriesDeclaredRangeAsNaNWhenAbsent();
    void parsesSourceAndTopicIdsFromHexOrDecimalStrings();

    void bufferCapacityInSamplesMode();
    void bufferCapacityInTimeMode();

    void appendFieldSampleRoutesByFieldIdAndTrimsToCapacity();
    void appendFieldSampleIgnoresUnboundFieldId();
    void appendFieldSampleFeedsMultipleSeriesWithSameFieldId();

    void resizeCarriesOverByPositionAndTrims();
    void resizeKeepsDataOnlyForTheSameField();

    void chartAxisGroupsGroupsSeriesByUnitInFirstAppearanceOrder();
    void chartAxisGroupsTreatsMissingUnitAsItsOwnGroup();
    void chartAxisGroupsEmptyForNoSeries();

    void gaugeConfigParsesSeries();
    void gaugeConfigMigratesLegacyFieldId();
    void gaugeConfigDefaultsToOneSeriesWhenUnconfigured();
    void gaugeConfigEmptySeriesArrayStaysEmpty();

    void statisticsOverTheWholeSeries();
    void statisticsOverASpanAndAnEmptyOne();
    void medianOfUnsortedDataAndSkippedMedian();
    void statisticsSkipNonFiniteSamples();
    void denseColumnsKeepExtremesNextToGaps();
};

void TestChartData::parsesDefaultsFromEmptyConfig() {
    const ChartConfig config = parseChartConfig(QJsonObject());

    QCOMPARE(config.sourceId, quint32(0));
    QCOMPARE(config.topicId, quint16(0));
    QCOMPARE(config.xAxisMode, ChartXAxisMode::Samples);
    QCOMPARE(config.sampleTimeMs, 100.0);
    QCOMPARE(config.xLimit, 500);
    QCOMPARE(config.yAxisMode, ChartYAxisMode::Auto);
    QCOMPARE(config.yMin, 0.0);
    QCOMPARE(config.yMax, 100.0);
    QCOMPARE(config.autoAxis, false);
    QCOMPARE(config.showGrid, true);
    QCOMPARE(config.decimals, 0);
    QVERIFY(config.series.isEmpty());
}

void TestChartData::parsesExplicitConfig() {
    QJsonObject json;
    json["sourceId"] = "0x11223344";
    json["topicId"] = "0x0101";

    QJsonObject xAxis;
    xAxis["mode"] = "time";
    xAxis["sampleTimeMs"] = 50.0;
    xAxis["limit"] = 10;
    json["xAxis"] = xAxis;

    QJsonObject yAxis;
    yAxis["mode"] = "fixed";
    yAxis["min"] = -5.0;
    yAxis["max"] = 5.0;
    yAxis["unit"] = "V";
    yAxis["autoAxis"] = true;
    yAxis["grid"] = false;
    yAxis["decimals"] = 3;
    json["yAxis"] = yAxis;

    QJsonObject one;
    one["name"] = "Accel X";
    one["fieldId"] = 3;
    one["color"] = "#ff0000";
    one["style"] = "dashed";
    one["unit"] = "m/s^2";
    one["min"] = -20.0;
    one["max"] = 20.0;
    QJsonArray series;
    series.append(one);
    json["series"] = series;

    const ChartConfig config = parseChartConfig(json);
    QCOMPARE(config.sourceId, quint32(0x11223344));
    QCOMPARE(config.topicId, quint16(0x0101));
    QCOMPARE(config.xAxisMode, ChartXAxisMode::Time);
    QCOMPARE(config.sampleTimeMs, 50.0);
    QCOMPARE(config.xLimit, 10);
    QCOMPARE(config.yAxisMode, ChartYAxisMode::Fixed);
    QCOMPARE(config.yMin, -5.0);
    QCOMPARE(config.yMax, 5.0);
    QCOMPARE(config.yUnit, QStringLiteral("V"));
    QCOMPARE(config.autoAxis, true);
    QCOMPARE(config.showGrid, false);
    QCOMPARE(config.decimals, 3);
    QCOMPARE(config.series.size(), 1);
    QCOMPARE(config.series[0].name, QStringLiteral("Accel X"));
    QCOMPARE(config.series[0].fieldId, quint16(3));
    QCOMPARE(config.series[0].color, QColor("#ff0000"));
    QCOMPARE(config.series[0].style, ChartSeriesStyle::Dashed);
    QCOMPARE(config.series[0].unit, QStringLiteral("m/s^2"));
    QCOMPARE(config.series[0].declaredMin, -20.0);
    QCOMPARE(config.series[0].declaredMax, 20.0);
}

void TestChartData::parsesSeriesDeclaredRangeAsNaNWhenAbsent() {
    // A field with no manifest-declared range (every field, until manifest
    // v3 ships) must parse to NaN, not some other placeholder like 0 -- 0 is
    // a real, plottable bound and would silently look "declared".
    const ChartConfig config = configWithFields({1});
    QVERIFY(qIsNaN(config.series[0].declaredMin));
    QVERIFY(qIsNaN(config.series[0].declaredMax));
}

void TestChartData::parsesSourceAndTopicIdsFromHexOrDecimalStrings() {
    QJsonObject json;
    json["sourceId"] = "287454020";  // decimal for 0x11223344
    json["topicId"] = "257";         // decimal for 0x0101
    const ChartConfig config = parseChartConfig(json);
    QCOMPARE(config.sourceId, quint32(0x11223344));
    QCOMPARE(config.topicId, quint16(0x0101));
}

void TestChartData::bufferCapacityInSamplesMode() {
    ChartConfig config;
    config.xAxisMode = ChartXAxisMode::Samples;
    config.xLimit = 250;
    QCOMPARE(chartBufferCapacity(config), 250);
}

void TestChartData::bufferCapacityInTimeMode() {
    ChartConfig config;
    config.xAxisMode = ChartXAxisMode::Time;
    config.xLimit = 2;  // seconds
    config.sampleTimeMs = 100.0;
    QCOMPARE(chartBufferCapacity(config), 20);  // 2000ms / 100ms

    config.xLimit = 1;
    config.sampleTimeMs = 3.0;
    QCOMPARE(chartBufferCapacity(config), 334);  // ceil(1000/3)
}

void TestChartData::appendFieldSampleRoutesByFieldIdAndTrimsToCapacity() {
    ChartConfig config = configWithFields({1, 2});
    config.xAxisMode = ChartXAxisMode::Samples;
    config.xLimit = 2;

    QVector<TelemetrySeriesBuffer> buffers(2);
    for (TelemetrySeriesBuffer& buffer : buffers) buffer.setCapacity(chartBufferCapacity(config));

    appendFieldSample(buffers, config, 1, 100, 1.0);
    appendFieldSample(buffers, config, 2, 100, 10.0);
    appendFieldSample(buffers, config, 1, 200, 3.0);
    appendFieldSample(buffers, config, 1, 300, 4.0);  // pushes series 0 past capacity 2

    QCOMPARE(buffers[0].values(), (QVector<double>{3.0, 4.0}));
    QCOMPARE(buffers[1].values(), (QVector<double>{10.0}));
    QCOMPARE(buffers[0].samples().first().timestampUs, quint64(200));
}

void TestChartData::appendFieldSampleIgnoresUnboundFieldId() {
    ChartConfig config = configWithFields({1});
    QVector<TelemetrySeriesBuffer> buffers(1);

    appendFieldSample(buffers, config, 99, 100, 42.0);  // no series bound to field 99

    QVERIFY(buffers[0].values().isEmpty());
}

void TestChartData::appendFieldSampleFeedsMultipleSeriesWithSameFieldId() {
    // Nothing stops two series (e.g. differently styled) from binding the
    // same field id -- both must receive the sample.
    ChartConfig config = configWithFields({5, 5});
    QVector<TelemetrySeriesBuffer> buffers(2);

    appendFieldSample(buffers, config, 5, 100, 7.0);

    QCOMPARE(buffers[0].values(), (QVector<double>{7.0}));
    QCOMPARE(buffers[1].values(), (QVector<double>{7.0}));
}

void TestChartData::resizeCarriesOverByPositionAndTrims() {
    ChartConfig config = configWithFields({1, 2, 3});
    config.xLimit = 100;

    QVector<TelemetrySeriesBuffer> previous(3);
    previous[0].append(1, 1.0);
    previous[0].append(2, 2.0);
    previous[0].append(3, 3.0);
    previous[1].append(1, 9.0);
    // previous[2] stays empty

    QVector<TelemetrySeriesBuffer> resized = resizeChartBuffers(previous, config, config);
    QCOMPARE(resized.size(), 3);
    QCOMPARE(resized[0].values(), (QVector<double>{1.0, 2.0, 3.0}));
    QCOMPARE(resized[1].values(), (QVector<double>{9.0}));
    QVERIFY(resized[2].values().isEmpty());

    // Shrinking capacity trims from the front (oldest first).
    config.xLimit = 2;
    resized = resizeChartBuffers(previous, config, config);
    QCOMPARE(resized[0].values(), (QVector<double>{2.0, 3.0}));
}

void TestChartData::resizeKeepsDataOnlyForTheSameField() {
    const ChartConfig before = configWithFields({1, 2, 3});
    QVector<TelemetrySeriesBuffer> previous(3);
    for (int i = 0; i < 3; ++i) {
        previous[i].append(1, double(i + 1));
    }

    // Row 0 re-pointed, the others swapped: data follows its field.
    const ChartConfig after = configWithFields({7, 3, 2});
    const QVector<TelemetrySeriesBuffer> resized = resizeChartBuffers(previous, before, after);
    QVERIFY(resized[0].samples().isEmpty());
    QCOMPARE(resized[1].values(), (QVector<double>{3.0}));
    QCOMPARE(resized[2].values(), (QVector<double>{2.0}));

    // The same field ids of another topic, source or device are other fields.
    ChartConfig otherTopic = before;
    otherTopic.topicId = 9;
    QVERIFY(resizeChartBuffers(previous, before, otherTopic)[0].samples().isEmpty());
    ChartConfig otherDevice = before;
    otherDevice.deviceId = QStringLiteral("other");
    QVERIFY(resizeChartBuffers(previous, before, otherDevice)[0].samples().isEmpty());
}

void TestChartData::chartAxisGroupsGroupsSeriesByUnitInFirstAppearanceOrder() {
    // Same unit merges into one group; a distinct unit starts a new one, in
    // the order units first appear -- not sorted, not grouped by fieldId.
    const ChartConfig config = configWithUnits({"m/s", "rad/s", "m/s", "%"});
    const QVector<ChartAxisGroup> groups = chartAxisGroups(config);

    QCOMPARE(groups.size(), 3);
    QCOMPARE(groups[0].unit, QStringLiteral("m/s"));
    QCOMPARE(groups[0].seriesIndices, (QVector<int>{0, 2}));
    QCOMPARE(groups[1].unit, QStringLiteral("rad/s"));
    QCOMPARE(groups[1].seriesIndices, (QVector<int>{1}));
    QCOMPARE(groups[2].unit, QStringLiteral("%"));
    QCOMPARE(groups[2].seriesIndices, (QVector<int>{3}));
}

void TestChartData::chartAxisGroupsTreatsMissingUnitAsItsOwnGroup() {
    const ChartConfig config = configWithUnits({"", "V", ""});
    const QVector<ChartAxisGroup> groups = chartAxisGroups(config);

    QCOMPARE(groups.size(), 2);
    QCOMPARE(groups[0].unit, QString());
    QCOMPARE(groups[0].seriesIndices, (QVector<int>{0, 2}));
    QCOMPARE(groups[1].unit, QStringLiteral("V"));
    QCOMPARE(groups[1].seriesIndices, (QVector<int>{1}));
}

void TestChartData::chartAxisGroupsEmptyForNoSeries() {
    QVERIFY(chartAxisGroups(ChartConfig()).isEmpty());
}

void TestChartData::gaugeConfigParsesSeries() {
    QJsonObject json;
    json["sourceId"] = "0x11223344";
    json["topicId"] = "0x0001";
    json["min"] = -1.0;
    json["max"] = 1.0;
    json["unit"] = "g";
    json["decimals"] = 3;

    QJsonArray series;
    series.append(seriesJson(2));
    QJsonObject ring2;
    ring2["name"] = "Y";
    ring2["fieldId"] = 3;
    ring2["color"] = "#22C55E";
    series.append(ring2);
    json["series"] = series;

    const GaugeConfig config = parseGaugeConfig(json);
    QCOMPARE(config.sourceId, quint32(0x11223344));
    QCOMPARE(config.topicId, quint16(0x0001));
    QCOMPARE(config.min, -1.0);
    QCOMPARE(config.max, 1.0);
    QCOMPARE(config.unit, QStringLiteral("g"));
    QCOMPARE(config.decimals, 3);
    QCOMPARE(config.series.size(), 2);
    QCOMPARE(config.series[0].fieldId, quint16(2));
    QCOMPARE(config.series[1].fieldId, quint16(3));
    QCOMPARE(config.series[1].name, QStringLiteral("Y"));
    QCOMPARE(config.series[1].color, QColor("#22C55E"));
}

void TestChartData::gaugeConfigMigratesLegacyFieldId() {
    // Pre-multi-ring save: a bare top-level fieldId instead of a series
    // array. Must still load as a single ring so old saved dashboards don't
    // go blank.
    QJsonObject json;
    json["fieldId"] = 5;

    const GaugeConfig config = parseGaugeConfig(json);
    QCOMPARE(config.series.size(), 1);
    QCOMPARE(config.series[0].fieldId, quint16(5));
}

void TestChartData::gaugeConfigDefaultsToOneSeriesWhenUnconfigured() {
    // A freshly-added gauge (config still the default empty object) gets one
    // placeholder ring instead of rendering blank.
    const GaugeConfig config = parseGaugeConfig(QJsonObject());
    QCOMPARE(config.series.size(), 1);
}

void TestChartData::gaugeConfigEmptySeriesArrayStaysEmpty() {
    // Distinct from the "never configured" case above: an explicit empty
    // array (e.g. the user removed every ring in the editor) must stay
    // empty, not silently regain a placeholder ring.
    QJsonObject json;
    json["series"] = QJsonArray();

    const GaugeConfig config = parseGaugeConfig(json);
    QVERIFY(config.series.isEmpty());
}

void TestChartData::statisticsOverTheWholeSeries() {
    const QVector<double> values = {3.0, -4.0, 1.0, 2.0};
    const SeriesStatistics stats = seriesStatistics(values, 0, values.size() - 1);
    QCOMPARE(stats.count, 4);
    QCOMPARE(stats.min, -4.0);
    QCOMPARE(stats.max, 3.0);
    QCOMPARE(stats.peakToPeak(), 7.0);
    QCOMPARE(stats.peak, 4.0);
    QCOMPARE(stats.mean, 0.5);
    QCOMPARE(stats.median, 1.5);  // mean of the two middle values, 1 and 2
    QCOMPARE(stats.rms, std::sqrt(30.0 / 4.0));
}

void TestChartData::statisticsOverASpanAndAnEmptyOne() {
    const QVector<double> values = {10.0, 1.0, 5.0, 3.0, 10.0};
    // [1..3] only: the odd count takes the middle value.
    const SeriesStatistics span = seriesStatistics(values, 1, 3);
    QCOMPARE(span.count, 3);
    QCOMPARE(span.max, 5.0);
    QCOMPARE(span.median, 3.0);
    // Clamped to the vector; a span past its end holds nothing.
    QCOMPARE(seriesStatistics(values, -5, 99).count, 5);
    QCOMPARE(seriesStatistics(values, 7, 9).count, 0);
    QCOMPARE(seriesStatistics({}, 0, 0).count, 0);
}

void TestChartData::medianOfUnsortedDataAndSkippedMedian() {
    // Even count, scrambled: sorted is 1 2 4 7 8 9 -> (4 + 7) / 2.
    const QVector<double> even = {9.0, 1.0, 7.0, 4.0, 8.0, 2.0};
    QCOMPARE(seriesStatistics(even, 0, even.size() - 1).median, 5.5);
    // Odd count with duplicates: sorted is 3 3 5 6 6 6 9 -> 6.
    const QVector<double> odd = {6.0, 3.0, 9.0, 6.0, 3.0, 5.0, 6.0};
    QCOMPARE(seriesStatistics(odd, 0, odd.size() - 1).median, 6.0);
    // The input is left untouched (the median works on a copy).
    QCOMPARE(even.first(), 9.0);

    // Without the median everything else is still computed.
    const SeriesStatistics noMedian =
        seriesStatistics(even, 0, even.size() - 1, /*withMedian=*/false);
    QCOMPARE(noMedian.count, 6);
    QCOMPARE(noMedian.min, 1.0);
    QCOMPARE(noMedian.max, 9.0);
    QCOMPARE(noMedian.mean, 31.0 / 6.0);
    QCOMPARE(noMedian.median, 0.0);
}

void TestChartData::statisticsSkipNonFiniteSamples() {
    const QVector<double> values = {qQNaN(), 3.0, -4.0, qInf(), 1.0, 2.0, qQNaN()};
    const SeriesStatistics stats = seriesStatistics(values, 0, values.size() - 1);
    QCOMPARE(stats.count, 4);
    QCOMPARE(stats.min, -4.0);
    QCOMPARE(stats.max, 3.0);
    QCOMPARE(stats.mean, 0.5);
    QCOMPARE(stats.median, 1.5);
    QCOMPARE(stats.rms, std::sqrt(30.0 / 4.0));
    QCOMPARE(seriesStatistics({qQNaN(), qInf()}, 0, 1).count, 0);
}

void TestChartData::denseColumnsKeepExtremesNextToGaps() {
    // Ten samples per pixel column. The second column starts with a gap and
    // peaks inside it: the peak must survive the reduction.
    constexpr int kSamples = 40;
    QVector<double> values(kSamples, 0.0);
    values[10] = qQNaN();
    values[14] = 9.0;
    values[17] = -9.0;
    // step 0.1, the newest sample at x = 3.95: columns 0..3.
    const QVector<int> kept = denseColumnSamples(values, 3.95, 0.1);
    QVERIFY(!kept.isEmpty());
    QVERIFY(kept.contains(14));
    QVERIFY(kept.contains(17));
    QVERIFY(kept.contains(10));  // the gap itself still breaks the line
    QVERIFY(std::is_sorted(kept.cbegin(), kept.cend()));

    // Sparse series are drawn whole.
    QVERIFY(denseColumnSamples(values, 400.0, 10.0).isEmpty());
}

}  // namespace

QTEST_MAIN(TestChartData)
#include "test_chartdata.moc"
