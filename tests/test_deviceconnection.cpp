#include <QSettings>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

#include "backend/backend.h"
#include "core/deviceconnection.h"
#include "core/serialmanager.h"
#include "core/usbhidmanager.h"
#include "devices/device.h"
#include "fakerobot.h"
#include "preferences/appsettings.h"

using traceview::AppSettings;
using traceview::Backend;
using traceview::ConnectionPhase;
using traceview::CommType;
using traceview::DeviceConnection;
using traceview::LineTerminator;
using traceview::TransportType;

namespace {

class TestDeviceConnection : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void startsDisconnectedWithABackend();
    void connectToWithEmptyPortNameStaysDisconnected();
    void connectToWithInvalidPortNameFailsWithoutCrashing();
    void disconnectFromStopsRetryingAfterAFailedAttempt();
    void setLineTerminatorForwardsToSerialManager();
    void usbHidTransportBuildsUsbHidManagerNotSerialManager();
    void setLineTerminatorIsNoopForUsbHidTransport();
    void exposesAsyncConnectionPhases();
    void disconnectInvalidatesAnActiveAttempt();
    void availabilitySuspendsAndResumesWithoutReplayingIntentAsCommands();
    void tcpTransportBuildsNeitherSerialNorUsbHidManager();
    void connectToTcpWithEmptyHostStaysDisconnected();
    void connectToTcpWithZeroPortStaysDisconnected();
    void connectToTcpReachesNegotiatingBtpAgainstALocalServer();
    void connectToTcpSessionRecoversWhenHelloResultNeverArrives();
    void reconnectBackoffKeepsPaceThenDoublesUpToACap();
    void disconnectWhileDialingStaysDisconnected();
    void aNewTargetWhileDialingReachesOnlyTheNewOne();
    void suspendWhileDialingKeepsRetryingAfterResume();
    void connectAfterDisconnectingInRecoveryDialsAgain();
    void aNewHostDoesNotInheritTheRecoveryOfTheOldOne();
    void aSilentPeerIsDroppedWithAutoReconnectOff();
    void aTransportNotInTheBuildOnlyReportsIt();
#ifdef TRACEVIEW_ENABLE_BLE
    void bleTransportBuildsNeitherSerialNorUsbHidManager();
    void connectToBleWithEmptyAddressStaysDisconnected();
#endif

private:
    static bool ready(const DeviceConnection& connection) {
        return connection.connectionPhase() == ConnectionPhase::Ready;
    }

    QTemporaryDir m_settingsDir;
};

// Its own settings: the retry interval must be short, and the user's untouched.
void TestDeviceConnection::initTestCase() {
    QVERIFY(m_settingsDir.isValid());
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_deviceconnection");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    AppSettings::instance().setReconnectIntervalSeconds(1);
}

void TestDeviceConnection::init() {
    AppSettings::instance().setAutoReconnect(true);
}

// TraceKit's recovery firmware, as far as the probe sees it: GET /status.
static void answerAsRecovery(QTcpServer& http) {
    QObject::connect(&http, &QTcpServer::newConnection, &http, [&http] {
        while (QTcpSocket* socket = http.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                socket->readAll();
                const QByteArray body = "{\"mode\":\"recovery\"}";
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\n"
                              "Content-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        }
    });
}

void TestDeviceConnection::disconnectWhileDialingStaysDisconnected() {
    FakeRobot robot;
    QVERIFY(robot.listen());
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    connection.connectToTcp(QStringLiteral("127.0.0.1"), robot.port(), QByteArray());
    connection.disconnectFrom();

    QTest::qWait(1000);
    QVERIFY(!connection.isConnected());
    QCOMPARE(robot.hellos, 0);
    QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);
}

void TestDeviceConnection::aNewTargetWhileDialingReachesOnlyTheNewOne() {
    FakeRobot oldRobot(0x0A0A0A0AU);
    FakeRobot newRobot(0x0B0B0B0BU);
    QVERIFY(oldRobot.listen());
    QVERIFY(newRobot.listen());
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    connection.connectToTcp(QStringLiteral("127.0.0.1"), oldRobot.port(), QByteArray());
    connection.connectToTcp(QStringLiteral("127.0.0.1"), newRobot.port(), QByteArray());

    QTRY_VERIFY_WITH_TIMEOUT(ready(connection), 5000);
    QCOMPARE(oldRobot.hellos, 0);
    QCOMPARE(newRobot.accepted, 1);
}

void TestDeviceConnection::suspendWhileDialingKeepsRetryingAfterResume() {
    FakeRobot robot;
    QVERIFY(robot.listen());
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    connection.connectToTcp(QStringLiteral("127.0.0.1"), robot.port(), QByteArray());
    connection.suspend();
    QTest::qWait(300);
    QVERIFY(!connection.isConnected());
    connection.resume();
    QTRY_VERIFY_WITH_TIMEOUT(ready(connection), 5000);

    robot.dropClient();
    QTRY_VERIFY_WITH_TIMEOUT(!ready(connection), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(ready(connection), 5000);
}

void TestDeviceConnection::connectAfterDisconnectingInRecoveryDialsAgain() {
    const QString address = QStringLiteral("127.0.0.5");
    QTcpServer http;
    if (!http.listen(QHostAddress(address), 80)) {
        QSKIP("the recovery probe asks port 80, not available here");
    }
    answerAsRecovery(http);
    FakeRobot robot;
    QVERIFY(robot.listen(0, address));
    const quint16 port = robot.port();
    robot.powerOff();

    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    QSignalSpy recovery(&connection, &DeviceConnection::recoveryChanged);
    connection.connectToTcp(address, port, QByteArray());
    QTRY_COMPARE_WITH_TIMEOUT(recovery.count(), 1, 10000);
    connection.disconnectFrom();
    QCOMPARE(recovery.last().at(0).toString(), QString());

    http.close();
    QVERIFY(robot.listen(port, address));
    connection.connectToTcp(address, port, QByteArray());
    QTRY_VERIFY_WITH_TIMEOUT(ready(connection), 5000);
}

void TestDeviceConnection::aNewHostDoesNotInheritTheRecoveryOfTheOldOne() {
    const QString address = QStringLiteral("127.0.0.6");
    QTcpServer http;
    if (!http.listen(QHostAddress(address), 80)) {
        QSKIP("the recovery probe asks port 80, not available here");
    }
    answerAsRecovery(http);
    QTcpServer closed;
    QVERIFY(closed.listen(QHostAddress(address)));
    const quint16 closedPort = closed.serverPort();
    closed.close();
    FakeRobot robot;
    QVERIFY(robot.listen());

    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    QSignalSpy recovery(&connection, &DeviceConnection::recoveryChanged);
    connection.connectToTcp(address, closedPort, QByteArray());
    QTRY_COMPARE_WITH_TIMEOUT(recovery.count(), 1, 10000);

    connection.connectToTcp(QStringLiteral("127.0.0.1"), robot.port(), QByteArray());
    QTRY_VERIFY_WITH_TIMEOUT(ready(connection), 5000);
    QCOMPARE(recovery.last().at(0).toString(), QString());
}

// Auto-reconnect decides whether to dial again, not whether a dead session
// may look alive. Waits out the real session watchdog.
void TestDeviceConnection::aSilentPeerIsDroppedWithAutoReconnectOff() {
    AppSettings::instance().setAutoReconnect(false);
    FakeRobot robot;
    QVERIFY(robot.listen());
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    connection.connectToTcp(QStringLiteral("127.0.0.1"), robot.port(), QByteArray());
    QTRY_VERIFY_WITH_TIMEOUT(ready(connection), 5000);

    robot.frozen = true;
    QTRY_VERIFY_WITH_TIMEOUT(!connection.isConnected(), 12000);
    QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);
    robot.frozen = false;
    QTest::qWait(1500);
    QCOMPARE(robot.accepted, 1);  // and not dialed again
}

void TestDeviceConnection::aTransportNotInTheBuildOnlyReportsIt() {
    for (const TransportType type :
         {TransportType::Serial, TransportType::UsbHid, TransportType::Ble}) {
        DeviceConnection::setUnsupportedForTesting(type);
        QVERIFY(!DeviceConnection::supportsTransport(type));
        {
            DeviceConnection connection(CommType::Btp, type);
            QSignalSpy errors(&connection, &DeviceConnection::errorOccurred);
            QVERIFY(!connection.isConnected());
            if (type == TransportType::Ble) {
                connection.connectToBle(QStringLiteral("Robot"), QByteArray());
            } else {
                connection.connectTo(QStringLiteral("target"), 115200);
            }
            QCOMPARE(errors.count(), 1);
            QVERIFY(connection.wantsConnection());
            connection.backend()->sendCommand("status");  // has nowhere to go
            connection.suspend();
            connection.resume();
            connection.retrySoon();
            QTest::qWait(20);
            QVERIFY(!connection.isConnected());
            QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);
            connection.disconnectFrom();
            QVERIFY(!connection.wantsConnection());
        }
        DeviceConnection::setUnsupportedForTesting(std::nullopt);
    }
}

void TestDeviceConnection::reconnectBackoffKeepsPaceThenDoublesUpToACap() {
    constexpr int tick = 6000;
    // The first attempts follow the retry tick: no extra wait.
    for (int n = 1; n < DeviceConnection::kFastReconnectAttempts; ++n) {
        QCOMPARE(DeviceConnection::reconnectBackoffMs(n, tick), 0);
    }
    const int fast = DeviceConnection::kFastReconnectAttempts;
    QCOMPARE(DeviceConnection::reconnectBackoffMs(fast, tick), 2 * tick);
    QCOMPARE(DeviceConnection::reconnectBackoffMs(fast + 1, tick), 4 * tick);
    QCOMPARE(DeviceConnection::reconnectBackoffMs(fast + 2, tick), 8 * tick);
    // Capped, and no overflow however long it has been failing.
    QCOMPARE(DeviceConnection::reconnectBackoffMs(fast + 3, tick),
             DeviceConnection::kMaxReconnectBackoffMs);
    QCOMPARE(DeviceConnection::reconnectBackoffMs(100000, tick),
             DeviceConnection::kMaxReconnectBackoffMs);
    // A zero/odd tick still backs off instead of retrying flat out.
    QVERIFY(DeviceConnection::reconnectBackoffMs(fast + 3, 0) > 0);
}

void TestDeviceConnection::startsDisconnectedWithABackend() {
    DeviceConnection connection(CommType::Btp);
    QVERIFY(!connection.isConnected());
    QCOMPARE(connection.transportType(), TransportType::Serial);
    QVERIFY(connection.serialTransport() != nullptr);
    QVERIFY(connection.usbHidManager() == nullptr);
    // Only CommType::Btp exists today -- the ctor must always build a
    // concrete Backend for it (see the switch in deviceconnection.cpp).
    QVERIFY(connection.backend() != nullptr);
}

void TestDeviceConnection::connectToWithEmptyPortNameStaysDisconnected() {
    DeviceConnection connection(CommType::Btp);
    QSignalSpy stateSpy(&connection, &DeviceConnection::connectionStateChanged);

    // Empty portName means "not configured" -- must never attempt open().
    connection.connectTo(QString(), 9600);

    QVERIFY(!connection.isConnected());
    QCOMPARE(stateSpy.count(), 0);
}

void TestDeviceConnection::connectToWithInvalidPortNameFailsWithoutCrashing() {
    DeviceConnection connection(CommType::Btp);

    connection.connectTo("__traceview_no_such_port__", 9600);

    // The immediate attempt made from within connectTo() fails synchronously
    // (same as SerialManager::open() on a bad name, see test_serialmanager),
    // so this doesn't need to wait out the retry timer to observe the result.
    QVERIFY(!connection.isConnected());
}

void TestDeviceConnection::disconnectFromStopsRetryingAfterAFailedAttempt() {
    DeviceConnection connection(CommType::Btp);
    connection.connectTo("__traceview_no_such_port__", 9600);
    QVERIFY(!connection.isConnected());

    // Must not crash or reassert intent once explicitly disconnected -- the
    // retry timer firing afterward (if it weren't stopped) would otherwise
    // keep calling open() on a target the caller asked to walk away from.
    connection.disconnectFrom();
    QVERIFY(!connection.isConnected());
}

void TestDeviceConnection::setLineTerminatorForwardsToSerialManager() {
    DeviceConnection connection(CommType::Btp);
    connection.setLineTerminator(int(LineTerminator::CrLf));
    QCOMPARE(connection.serialTransport()->lineTerminator(), LineTerminator::CrLf);
}

void TestDeviceConnection::usbHidTransportBuildsUsbHidManagerNotSerialManager() {
    DeviceConnection connection(CommType::Btp, TransportType::UsbHid);
    QCOMPARE(connection.transportType(), TransportType::UsbHid);
    QVERIFY(connection.serialTransport() == nullptr);
    QVERIFY(connection.usbHidManager() != nullptr);
    QVERIFY(connection.backend() != nullptr);
    QVERIFY(!connection.isConnected());
}

void TestDeviceConnection::setLineTerminatorIsNoopForUsbHidTransport() {
    // No SerialManager to forward to (raw-text control commands don't exist
    // over USB HID, see device.h's Device::lineTerminator comment) -- must
    // not crash.
    DeviceConnection connection(CommType::Btp, TransportType::UsbHid);
    connection.setLineTerminator(int(LineTerminator::CrLf));
    QVERIFY(connection.serialTransport() == nullptr);
}

void TestDeviceConnection::exposesAsyncConnectionPhases() {
    DeviceConnection connection(CommType::Btp);
    QSignalSpy phaseSpy(&connection, &DeviceConnection::connectionPhaseChanged);

    QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);
    connection.connectTo("__traceview_no_such_port__", 9600);

    QVERIFY(phaseSpy.count() >= 2);
    QCOMPARE(phaseSpy.at(0).at(0).value<ConnectionPhase>(), ConnectionPhase::Connecting);
    QCOMPARE(phaseSpy.at(1).at(0).value<ConnectionPhase>(),
             ConnectionPhase::PreparingTransport);
    QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);
}

void TestDeviceConnection::disconnectInvalidatesAnActiveAttempt() {
    DeviceConnection connection(CommType::Btp);
    QSignalSpy phaseSpy(&connection, &DeviceConnection::connectionPhaseChanged);

    connection.connectTo("__traceview_no_such_port__", 9600);
    connection.disconnectFrom();

    QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);
    QVERIFY(!connection.wantsConnection());
    const int phasesAfterDisconnect = phaseSpy.count();
    QTest::qWait(50);
    QCOMPARE(phaseSpy.count(), phasesAfterDisconnect);
}

void TestDeviceConnection::availabilitySuspendsAndResumesWithoutReplayingIntentAsCommands() {
    DeviceConnection connection(CommType::Btp);
    QSignalSpy availabilitySpy(&connection, &DeviceConnection::availabilityChanged);

    connection.connectTo("__traceview_no_such_port__", 9600);
    connection.suspend();

    QVERIFY(!connection.isAvailable());
    QVERIFY(connection.wantsConnection());
    QVERIFY(!connection.isConnected());
    QCOMPARE(connection.connectionPhase(), ConnectionPhase::Disconnected);

    connection.resume();
    QVERIFY(connection.isAvailable());
    QCOMPARE(connection.wantsConnection(), true);
    QCOMPARE(availabilitySpy.count(), 2);
    QCOMPARE(availabilitySpy.at(0).at(0).toBool(), false);
    QCOMPARE(availabilitySpy.at(1).at(0).toBool(), true);
}

void TestDeviceConnection::tcpTransportBuildsNeitherSerialNorUsbHidManager() {
    // Regression: the ctor's switch on TransportType used to have no case
    // for Tcp at all, leaving the base Transport* null while the rest of
    // the class (session-start mode, the write-rejection lambda, ...)
    // already treated Tcp as fully supported -- the first connectTo-style
    // call then dereferenced a null transport. This just needs to survive
    // construction and report the right shape.
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    QCOMPARE(connection.transportType(), TransportType::Tcp);
    QVERIFY(connection.serialTransport() == nullptr);
    QVERIFY(connection.usbHidManager() == nullptr);
    QVERIFY(connection.backend() != nullptr);
    QVERIFY(!connection.isConnected());
}

void TestDeviceConnection::connectToTcpWithEmptyHostStaysDisconnected() {
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    QSignalSpy stateSpy(&connection, &DeviceConnection::connectionStateChanged);

    // Empty host means "not configured" -- must never attempt open(), same
    // contract as connectTo() with an empty target.
    connection.connectToTcp(QString(), 44300, QByteArray());

    QVERIFY(!connection.isConnected());
    QVERIFY(!connection.wantsConnection());
    QCOMPARE(stateSpy.count(), 0);
}

void TestDeviceConnection::connectToTcpWithZeroPortStaysDisconnected() {
    DeviceConnection connection(CommType::Btp, TransportType::Tcp);

    connection.connectToTcp(QStringLiteral("127.0.0.1"), 0, QByteArray());

    QVERIFY(!connection.isConnected());
    QVERIFY(!connection.wantsConnection());
}

void TestDeviceConnection::connectToTcpReachesNegotiatingBtpAgainstALocalServer() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    DeviceConnection connection(CommType::Btp, TransportType::Tcp);
    QSignalSpy phaseSpy(&connection, &DeviceConnection::connectionPhaseChanged);

    connection.connectToTcp(QStringLiteral("127.0.0.1"), server.serverPort(), QByteArray());

    // No BTP responder on the other end, so this never reaches Ready, but
    // the transport connecting must promote the phase past PreparingTransport
    // instead of the connectionStateChanged(true) getting silently dropped --
    // which is exactly what happened while TcpTransport ran its own
    // independent reconnect loop underneath DeviceConnection's phase gate.
    QTRY_COMPARE_WITH_TIMEOUT(connection.connectionPhase(), ConnectionPhase::NegotiatingBtp, 2000);
}

// A TCP server that accepts the connection but never answers HELLO. After
// kMaxHelloAttempts unanswered HELLOs (kHelloTimeoutMs each, ~9 s) BtpBackend
// emits sessionRecoveryNeeded(), and DeviceConnection closes the transport.
// Waits out the real timeout: kHelloTimeoutMs has no test hook.
void TestDeviceConnection::connectToTcpSessionRecoversWhenHelloResultNeverArrives() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    DeviceConnection connection(CommType::Btp, TransportType::Tcp);

    connection.connectToTcp(QStringLiteral("127.0.0.1"), server.serverPort(), QByteArray());
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 1000);
    QTcpSocket* peer = server.nextPendingConnection();
    QVERIFY(peer != nullptr);

    QTRY_COMPARE_WITH_TIMEOUT(connection.connectionPhase(), ConnectionPhase::NegotiatingBtp, 2000);

    // Silence from here on -- no HELLO_RESULT ever comes back. The session
    // watchdog must notice on its own and fall back to Disconnected (from
    // which the retry timer takes over) instead of sitting in
    // NegotiatingBtp forever.
    QTRY_COMPARE_WITH_TIMEOUT(connection.connectionPhase(), ConnectionPhase::Disconnected, 12000);
    // Recovery, not disconnectFrom(): the caller's intent to be connected
    // must survive so the retry timer actually retries.
    QVERIFY(connection.wantsConnection());

    peer->deleteLater();
}

#ifdef TRACEVIEW_ENABLE_BLE
void TestDeviceConnection::bleTransportBuildsNeitherSerialNorUsbHidManager() {
    // Same regression shape as tcpTransportBuildsNeitherSerialNorUsbHidManager
    // above, for Ble's own ctor case (deviceconnection.cpp).
    DeviceConnection connection(CommType::Btp, TransportType::Ble);
    QCOMPARE(connection.transportType(), TransportType::Ble);
    QVERIFY(connection.serialTransport() == nullptr);
    QVERIFY(connection.usbHidManager() == nullptr);
    QVERIFY(connection.backend() != nullptr);
    QVERIFY(!connection.isConnected());
}

void TestDeviceConnection::connectToBleWithEmptyAddressStaysDisconnected() {
    DeviceConnection connection(CommType::Btp, TransportType::Ble);
    QSignalSpy stateSpy(&connection, &DeviceConnection::connectionStateChanged);

    // Empty address means "not configured" -- must never attempt
    // BleTransport::open() (which would need real Bluetooth hardware/a real
    // peripheral, neither available in CI -- see test_bletransport.cpp's own
    // comment), same contract as connectTo()/connectToTcp() with nothing
    // configured.
    connection.connectToBle(QString(), QByteArray());

    QVERIFY(!connection.isConnected());
    QVERIFY(!connection.wantsConnection());
    QCOMPARE(stateSpy.count(), 0);
}
#endif

}  // namespace

QTEST_MAIN(TestDeviceConnection)
#include "test_deviceconnection.moc"
