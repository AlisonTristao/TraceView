// Disconnecting a device from its card or from the connect_device tool, in
// the real MainWindow: the link must close and stay closed. A device's live
// state is re-applied to its connection on every change, the disconnect's own
// included, so only the whole window shows whether the intent survives.

#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <optional>

#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "devices/devicecard.h"
#include "devices/devicesgrid.h"
#include "fakerobot.h"
#include "preferences/appsettings.h"

using namespace traceview;

class TestDeviceDisconnect : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void staysDisconnected_data();
    void staysDisconnected();
    void stopsSearchingForAnAutomaticLink();

private:
    static QPushButton* buttonOf(DevicesGrid* grid, const QString& id);

    QTemporaryDir m_settingsDir;
};

void TestDeviceDisconnect::initTestCase() {
    QVERIFY(m_settingsDir.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_devicedisconnect");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
    AppSettings::instance().setAutoReconnect(true);
    AppSettings::instance().setReconnectIntervalSeconds(1);
}

void TestDeviceDisconnect::staysDisconnected_data() {
    QTest::addColumn<bool>("byTool");
    QTest::newRow("card button") << false;
    QTest::newRow("connect_device tool") << true;
}

void TestDeviceDisconnect::staysDisconnected() {
    QFETCH(bool, byTool);
    FakeRobot robot;
    QVERIFY(robot.listen());

    MainWindow window;
    auto* grid = window.findChild<DevicesGrid*>();
    auto* tools = window.findChild<ToolRegistry*>();
    QVERIFY(grid);
    QVERIFY(tools);
    Device device;
    device.name = "Robot";
    device.transportType = TransportType::Tcp;
    device.tcpHost = "127.0.0.1";
    device.tcpPort = robot.port();
    const QString id = grid->addDevice(device);

    QPushButton* button = buttonOf(grid, id);
    QVERIFY(button);
    QTRY_COMPARE_WITH_TIMEOUT(button->text(), QString("Disconnect"), 10000);
    const int acceptedBefore = robot.accepted;

    const auto setConnected = [&](bool connected) -> QJsonObject {
        std::optional<AgentToolResult> result;
        tools->call("connect_device", {{"deviceId", id}, {"connected", connected}},
                    [&](const AgentToolResult& r) { result = r; });
        return result ? result->structured : QJsonObject();
    };
    if (byTool) {
        const QJsonObject state = setConnected(false);
        QCOMPARE(state.value("connected"), QJsonValue(false));
        QCOMPARE(state.value("connecting"), QJsonValue(false));
    } else {
        button->click();
    }

    // Three retry intervals: a surviving retry loop would have dialed again.
    QTest::qWait(3000);
    QCOMPARE(robot.accepted, acceptedBefore);
    QCOMPARE(button->text(), QString("Connect"));
    QVERIFY(button->isEnabled());

    // Off by choice, not broken: the same button brings it back.
    button->click();
    QTRY_COMPARE_WITH_TIMEOUT(button->text(), QString("Disconnect"), 10000);
}

QPushButton* TestDeviceDisconnect::buttonOf(DevicesGrid* grid, const QString& id) {
    for (DeviceCard* card : grid->findChildren<DeviceCard*>()) {
        if (card->device().id == id) {
            return card->findChild<QPushButton*>("deviceConnectButton");
        }
    }
    return nullptr;
}

// An automatic link with no robot found has nothing to dial, so its
// connection is not "wanted", yet the app keeps looking until told to stop.
void TestDeviceDisconnect::stopsSearchingForAnAutomaticLink() {
    MainWindow window;
    auto* grid = window.findChild<DevicesGrid*>();
    QVERIFY(grid);
    Device device;
    device.name = "Robot";
    device.robotName = "no-such-robot";
    device.transportType = TransportType::Serial;
    device.autoTarget = true;
    QPushButton* button = buttonOf(grid, grid->addDevice(device));
    QVERIFY(button);
    QCOMPARE(button->text(), QString("Stop"));
    button->click();
    QCOMPARE(button->text(), QString("Connect"));
    QTest::qWait(1500);  // past the 1 s search tick
    QCOMPARE(button->text(), QString("Connect"));
}

QTEST_MAIN(TestDeviceDisconnect)
#include "test_devicedisconnect.moc"
