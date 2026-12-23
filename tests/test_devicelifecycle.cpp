// The whole way from a device card to the robot and back: MainWindow,
// DevicesGrid and DeviceConnection wired as in the app, against a robot on
// 127.0.0.1. Covers what only shows up in that loop, where a connection's own
// signals come back to it as a device change.

#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "core/mainwindow.h"
#include "devices/devicesgrid.h"
#include "fakerobot.h"
#include "preferences/appsettings.h"

using namespace traceview;

class TestDeviceLifecycle : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void aDisconnectedDeviceStaysDisconnected();
    void aSwitchedOffHubChildStaysOffWhenItsHubComesBack();

private:
    static Device tcpDevice(const QString& id, quint16 port);
    static Device hubChild(const QString& id, const QString& parentId, quint32 peerSourceId);
    Device device(const QString& id) const;
    bool identified(const QString& id) const;

    QTemporaryDir m_settingsDir;
    std::unique_ptr<MainWindow> m_window;
    DevicesGrid* m_grid = nullptr;
};

void TestDeviceLifecycle::initTestCase() {
    QVERIFY(m_settingsDir.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_devicelifecycle");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
    AppSettings::instance().setReconnectIntervalSeconds(1);
}

void TestDeviceLifecycle::init() {
    AppSettings::instance().setAutoReconnect(true);
    m_window = std::make_unique<MainWindow>();
    m_grid = m_window->findChild<DevicesGrid*>();
    QVERIFY(m_grid);
    m_grid->fromJson({});
}

void TestDeviceLifecycle::cleanup() {
    m_grid = nullptr;
    m_window.reset();
}

Device TestDeviceLifecycle::tcpDevice(const QString& id, quint16 port) {
    Device device;
    device.id = id;
    device.name = id;
    device.transportType = TransportType::Tcp;
    device.tcpHost = QStringLiteral("127.0.0.1");
    device.tcpPort = port;
    return device;
}

Device TestDeviceLifecycle::hubChild(const QString& id, const QString& parentId,
                                     quint32 peerSourceId) {
    Device device;
    device.id = id;
    device.name = id;
    device.transportType = TransportType::HubChannel;
    device.parentDeviceId = parentId;
    device.peerSourceId = peerSourceId;
    return device;
}

Device TestDeviceLifecycle::device(const QString& id) const {
    const QVector<Device> devices = m_grid->devices();
    for (const Device& candidate : devices) {
        if (candidate.id == id) {
            return candidate;
        }
    }
    return {};
}

bool TestDeviceLifecycle::identified(const QString& id) const {
    const Device current = device(id);
    return current.connected && !current.btpId.isEmpty();
}

void TestDeviceLifecycle::aDisconnectedDeviceStaysDisconnected() {
    FakeRobot robot;
    QVERIFY(robot.listen());
    m_grid->addDevice(tcpDevice("robot", robot.port()));
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);

    emit m_grid->connectToggleRequested("robot");
    QTRY_VERIFY(!device("robot").connected);
    const int acceptedBefore = robot.accepted;
    QTest::qWait(2500);  // two retry ticks
    QVERIFY(!device("robot").connected);
    QCOMPARE(robot.accepted, acceptedBefore);

    // The same button still brings it back.
    emit m_grid->connectToggleRequested("robot");
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);
}

void TestDeviceLifecycle::aSwitchedOffHubChildStaysOffWhenItsHubComesBack() {
    FakeRobot hub;
    QVERIFY(hub.listen());
    // Children first: a project may list them before their hub.
    m_grid->addDevice(hubChild("kept", "hub", 0x11U));
    m_grid->addDevice(hubChild("off", "hub", 0x22U));
    m_grid->addDevice(tcpDevice("hub", hub.port()));
    QTRY_VERIFY_WITH_TIMEOUT(device("kept").connected && device("off").connected, 10000);

    emit m_grid->connectToggleRequested("off");
    QTRY_VERIFY(!device("off").connected);

    hub.dropClient();
    QTRY_VERIFY_WITH_TIMEOUT(!device("kept").connected, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(device("kept").connected, 10000);
    QTest::qWait(1500);
    QVERIFY(!device("off").connected);

    emit m_grid->connectToggleRequested("off");
    QTRY_VERIFY_WITH_TIMEOUT(device("off").connected, 5000);
}

QTEST_MAIN(TestDeviceLifecycle)
#include "test_devicelifecycle.moc"
