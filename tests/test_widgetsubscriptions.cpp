#include <QJsonArray>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "backend/backend.h"
#include "core/deviceconnection.h"
#include "core/mainwindow.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "dashboard/widgets/chartwidgets.h"
#include "devices/devicesgrid.h"
#include "preferences/appsettings.h"

using namespace traceview;

namespace {

// Reads the protected sample buffers of a chart MainWindow built.
struct ChartPeek : ChartWidgetBase {
    static QVector<double> values(ChartWidgetBase* chart, int series) {
        return (chart->*&ChartPeek::m_seriesBuffers)[series].values();
    }
};

QJsonObject chartConfig(const QString& deviceId, const QString& topicId) {
    return {{"deviceId", deviceId},
            {"sourceId", "0x00000007"},
            {"topicId", topicId},
            {"series", QJsonArray{QJsonObject{{"fieldId", 1}, {"name", "x"}}}}};
}

TelemetryFieldBinding binding(quint16 topicId) {
    TelemetryFieldBinding out;
    out.sourceId = 7;
    out.topicId = topicId;
    out.fieldId = 1;
    return out;
}

}  // namespace

// The samples MainWindow delivers to the charts of the open dashboard.
class TestWidgetSubscriptions : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void chartSamplesFollowItsTopic();

private:
    QTemporaryDir m_settingsDir;
};

void TestWidgetSubscriptions::initTestCase() {
    QVERIFY(m_settingsDir.isValid());
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_widgetsubscriptions");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
}

void TestWidgetSubscriptions::chartSamplesFollowItsTopic() {
    MainWindow window;
    auto* devices = window.findChild<DevicesGrid*>();
    auto* grid = window.findChild<DashboardGrid*>();
    QVERIFY(devices);
    QVERIFY(grid);
    Device device;
    device.name = "Robot";
    device.transportType = TransportType::Tcp;  // no host: nothing to connect to
    const QString deviceId = devices->addDevice(device);
    const QList<DeviceConnection*> connections = window.findChildren<DeviceConnection*>();
    QCOMPARE(connections.size(), 1);
    Backend* backend = connections.first()->backend();
    QVERIFY(backend);

    grid->fromJson({{"items", QJsonArray{QJsonObject{{"id", "chart"},
                                                     {"key", "chart"},
                                                     {"type", "dummy_line"},
                                                     {"x", 0.0},
                                                     {"y", 0.0},
                                                     {"width", 0.5},
                                                     {"height", 0.5},
                                                     {"config", chartConfig(deviceId, "0x0101")}}}}});
    auto* chart = dynamic_cast<ChartWidgetBase*>(grid->keyedWidgets().value("chart"));
    QVERIFY(chart);
    // One registration for its topic, not one connection per chart.
    QCOMPARE(TopicSampleDispatcher::of(backend)->count(), 1);

    emit backend->fieldSample(binding(0x0101), 1, 1.0);
    emit backend->fieldSample(binding(0x0102), 1, 2.0);
    QCOMPARE(ChartPeek::values(chart, 0), QVector<double>{1.0});

    // Moved to another topic of the same device: only that one arrives, and
    // the old topic's sample is gone.
    grid->setItemConfig("chart", chartConfig(deviceId, "0x0102"));
    QCOMPARE(TopicSampleDispatcher::of(backend)->count(), 1);
    emit backend->fieldSample(binding(0x0101), 2, 3.0);
    emit backend->fieldSample(binding(0x0102), 2, 4.0);
    QCOMPARE(ChartPeek::values(chart, 0), QVector<double>{4.0});
}

QTEST_MAIN(TestWidgetSubscriptions)
#include "test_widgetsubscriptions.moc"
