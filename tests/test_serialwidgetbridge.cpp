#include <QJsonArray>
#include <QtTest>

#include "core/deviceconnection.h"
#include "core/serialwidgetbridge.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/widgets/controlwidgets.h"
#include "devices/device.h"

using namespace traceview;

// SerialWidgetBridge between a dashboard control and its device.
class TestSerialWidgetBridge : public QObject {
    Q_OBJECT

private slots:
    void aRefusedToggleShowsItsOldPosition();
    void anUnboundToggleStillFlips();
};

namespace {

QJsonObject toggleOn(const QString& deviceId) {
    const QJsonObject geometry{{"x", 0.0}, {"y", 0.0}, {"width", 0.25}, {"height", 0.25}};
    return {{"items",
             QJsonArray{QJsonObject{{"id", "t"},
                                    {"type", "toggle_switch"},
                                    {"layouts", QJsonObject{{"small", geometry},
                                                            {"medium", geometry},
                                                            {"large", geometry}}},
                                    {"config", QJsonObject{{"deviceId", deviceId},
                                                           {"onCommand", "on"},
                                                           {"offCommand", "off"}}}}}}};
}

}  // namespace

// Not connected, so "on" goes nowhere: the switch must not claim it did.
void TestSerialWidgetBridge::aRefusedToggleShowsItsOldPosition() {
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    DashboardGrid grid;
    SerialWidgetBridge bridge(&grid, [&](const QString&) { return &connection; });
    grid.fromJson(toggleOn("robot"));
    auto* knob = grid.findChild<ToggleSwitchWidget*>()->findChild<QAbstractButton*>();
    QTest::mouseClick(knob, Qt::LeftButton);
    QVERIFY(!knob->isChecked());
}

void TestSerialWidgetBridge::anUnboundToggleStillFlips() {
    DashboardGrid grid;
    SerialWidgetBridge bridge(&grid, [](const QString&) -> DeviceConnection* { return nullptr; });
    grid.fromJson(toggleOn(QString()));
    auto* knob = grid.findChild<ToggleSwitchWidget*>()->findChild<QAbstractButton*>();
    QTest::mouseClick(knob, Qt::LeftButton);
    QVERIFY(knob->isChecked());
}

QTEST_MAIN(TestSerialWidgetBridge)
#include "test_serialwidgetbridge.moc"
