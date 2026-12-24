// The whole way from a device card to the robot and back: MainWindow,
// DevicesGrid and DeviceConnection wired as in the app, against a robot on
// 127.0.0.1. Covers what only shows up in that loop, where a connection's own
// signals come back to it as a device change.

#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "backend/backend.h"
#include "core/deviceconnection.h"
#include "core/mainwindow.h"
#include "core/startuploadingoverlay.h"
#include "devices/devicesgrid.h"
#include "diagnostics/notificationlog.h"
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
    void aDropWithAutoReconnectOffIsNotDialedAgain();
    void changingTheTransportLeavesOneConnection();
    void aLinkNotInTheBuildGivesWayToTheNextOne();
    void aRenamedDeviceSpeaksUnderItsNewName();
    void theSameHandshakeFailureIsPostedOnce();
    void anotherRobotAtTheSameHostIsReportedOnce();

private:
    static Device tcpDevice(const QString& id, quint16 port);
    static Device hubChild(const QString& id, const QString& parentId, quint32 peerSourceId);
    Device device(const QString& id) const;
    bool identified(const QString& id) const;
    // The devices' own connections (scan probes belong to other parents).
    QList<DeviceConnection*> connections() const;
    int notificationsContaining(const QString& text) const;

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
    m_window->show();
    // Until then the startup project is still to come, and replaces the devices.
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findChild<StartupLoadingOverlay*>() == nullptr, 10000);
    m_grid = m_window->findChild<DevicesGrid*>();
    QVERIFY(m_grid);
    m_grid->fromJson({});
    QTRY_COMPARE(connections().size(), 0);  // the startup project's are deleted later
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

QList<DeviceConnection*> TestDeviceLifecycle::connections() const {
    return m_window->findChildren<DeviceConnection*>(QString(), Qt::FindDirectChildrenOnly);
}

int TestDeviceLifecycle::notificationsContaining(const QString& text) const {
    int count = 0;
    for (const NotificationEntry& entry : m_window->findChild<NotificationLog*>()->entries()) {
        count += entry.text.contains(text) ? 1 : 0;
    }
    return count;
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

    // Counted, not seen: the hub can be back before a poll sees the child down.
    const int acceptedBefore = hub.accepted;
    hub.dropClient();
    QTRY_VERIFY_WITH_TIMEOUT(hub.accepted > acceptedBefore, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(device("kept").connected, 10000);
    QTest::qWait(1500);
    QVERIFY(!device("off").connected);

    emit m_grid->connectToggleRequested("off");
    QTRY_VERIFY_WITH_TIMEOUT(device("off").connected, 5000);
}

void TestDeviceLifecycle::aDropWithAutoReconnectOffIsNotDialedAgain() {
    AppSettings::instance().setAutoReconnect(false);
    FakeRobot robot;
    QVERIFY(robot.listen());
    m_grid->addDevice(tcpDevice("robot", robot.port()));
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);

    robot.dropClient();
    QTRY_VERIFY(!device("robot").connected);
    QTest::qWait(1500);
    QVERIFY(!device("robot").connected);
    QCOMPARE(robot.accepted, 1);
}

void TestDeviceLifecycle::changingTheTransportLeavesOneConnection() {
    FakeRobot robot;
    QVERIFY(robot.listen());
    m_grid->addDevice(tcpDevice("robot", robot.port()));
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);

    Device edited = device("robot");
    edited.transportType = TransportType::Serial;
    edited.portName = "__traceview_no_such_port__";
    m_grid->updateDevice(edited);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(connections().size(), 1);
    QCOMPARE(connections().first()->transportType(), TransportType::Serial);
    QVERIFY(!device("robot").connected);
    QVERIFY(device("robot").btpId.isEmpty());
    QTRY_VERIFY(!robot.hasClient());

    m_grid->undoStack()->undo();
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(connections().size(), 1);
}

void TestDeviceLifecycle::aLinkNotInTheBuildGivesWayToTheNextOne() {
    DeviceConnection::setUnsupportedForTesting(TransportType::UsbHid);
    FakeRobot robot;
    QVERIFY(robot.listen());
    Device both = tcpDevice("robot", 0);
    both.transportType = TransportType::UsbHid;
    both.usbPath = "hid-path-from-another-computer";
    DeviceLink tcp;
    tcp.transportType = TransportType::Tcp;
    tcp.tcpHost = "127.0.0.1";
    tcp.tcpPort = robot.port();
    both.extraLinks.append(tcp);
    m_grid->addDevice(both);
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 15000);
    QCOMPARE(device("robot").activeLink, 1);
    DeviceConnection::setUnsupportedForTesting(std::nullopt);
}

void TestDeviceLifecycle::aRenamedDeviceSpeaksUnderItsNewName() {
    m_grid->addDevice(tcpDevice("robot", 0));
    Device renamed = device("robot");
    renamed.name = "New name";
    m_grid->updateDevice(renamed);

    QCOMPARE(connections().size(), 1);
    emit connections().first()->backend()->statusMessage("hello", 1000, StatusSeverity::Info);
    const NotificationEntry last = m_window->findChild<NotificationLog*>()->entries().last();
    QCOMPARE(last.text, QString("hello"));
    QCOMPARE(last.source, QString("New name"));
}

// A robot that accepts and never answers fails its handshake every few
// seconds for as long as it is left on.
void TestDeviceLifecycle::theSameHandshakeFailureIsPostedOnce() {
    m_grid->addDevice(tcpDevice("robot", 0));
    Backend* backend = connections().first()->backend();
    for (int i = 0; i < 3; ++i) {
        emit backend->statusMessage("handshake failed", 1000, StatusSeverity::Error);
    }
    QCOMPARE(notificationsContaining("handshake failed"), 1);

    // After a session it is news again.
    emit backend->deviceIdentified("BTP/1", "0x0A0B0C0D");
    emit backend->statusMessage("handshake failed", 1000, StatusSeverity::Error);
    QCOMPARE(notificationsContaining("handshake failed"), 2);
}

void TestDeviceLifecycle::anotherRobotAtTheSameHostIsReportedOnce() {
    FakeRobot first(0x0A0A0A0AU);
    QVERIFY(first.listen());
    const quint16 port = first.port();
    m_grid->addDevice(tcpDevice("robot", port));
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);
    QCOMPARE(notificationsContaining("different robot"), 0);

    first.powerOff();
    FakeRobot second(0x0B0B0B0BU);
    QVERIFY(second.listen(port));
    QTRY_COMPARE_WITH_TIMEOUT(device("robot").btpId, QString("0X0B0B0B0B"), 10000);
    QCOMPARE(notificationsContaining("different robot"), 1);

    // Counted, not seen, as above.
    const int acceptedBefore = second.accepted;
    second.dropClient();
    QTRY_VERIFY_WITH_TIMEOUT(second.accepted > acceptedBefore, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(identified("robot"), 10000);
    QCOMPARE(notificationsContaining("different robot"), 1);
}

QTEST_MAIN(TestDeviceLifecycle)
#include "test_devicelifecycle.moc"
