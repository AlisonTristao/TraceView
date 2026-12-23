#include <QJsonArray>
#include <QJsonObject>
#include <QPushButton>
#include <QSignalSpy>
#include <QtTest>

#include "devices/device.h"
#include "devices/devicecard.h"
#include "devices/devicesgrid.h"

using traceview::CommType;
using traceview::CachedDeviceDescription;
using traceview::Device;
using traceview::DeviceCard;
using traceview::DevicesGrid;
using traceview::deviceToJson;
using traceview::TransportType;

namespace {

Device makeDevice(const QString& name) {
    Device device;
    device.name = name;
    device.commType = CommType::Btp;
    return device;
}

DeviceCard* cardFor(const DevicesGrid& grid, const QString& id) {
    for (DeviceCard* card : grid.findChildren<DeviceCard*>()) {
        if (card->device().id == id) {
            return card;
        }
    }
    return nullptr;
}

}  // namespace

class TestDevicesGrid : public QObject {
    Q_OBJECT

private slots:
    void addDeviceReturnsUsableIdAndOrdersLeftToRightThenWraps();
    void removeDeviceCompactsRemainingLayout();
    void updateDeviceRefreshesCardData();
    void cardFallsBackToCachedInfoOnlyWhileNothingLiveIsReported();
    void clickSelectsCardAndReplacesPreviousSelection();
    void removeSelectedRemovesTheSelectedDevice();
    void removeDeviceClearsSelectionIfRemovedDeviceWasSelected();
    void toJsonFromJsonRoundTripsTheWholeList();
    void fromJsonReplacesRatherThanMerges();
    void removingAHubWithChildrenIsRefusedAndExplained();
    void editingKeepsTheLiveStateOfTheMoment();
    void undoingAnEditKeepsWhatWasLearnedSince();
    void undoingARemovalStartsDisconnected();
    void connectButtonFollowsStateAndIntent();
};

// The config dialog hands back a snapshot taken when it opened.
void TestDevicesGrid::editingKeepsTheLiveStateOfTheMoment() {
    DevicesGrid grid;
    const QString id = grid.addDevice(makeDevice("Robot"));
    grid.setDeviceKeyRejected(id, true);
    Device snapshot = grid.devices().first();

    grid.setDeviceKeyRejected(id, false);
    grid.setDeviceConnected(id, true);
    grid.setDeviceIdentity(id, "BTP/1", "0x01020304");
    grid.setDeviceReportedInfo(id, {{"fw_version", "Firmware", "1.0"}});
    grid.setDevicePeerState(id, true, true, 7, -40, 12);
    snapshot.peerPassword = "right";
    QSignalSpy updates(&grid, &DevicesGrid::deviceUpdated);
    grid.updateDevice(snapshot);

    const auto checkLive = [&grid](const Device& device) {
        QVERIFY(!device.keyRejected);
        QVERIFY(device.connected);
        QCOMPARE(device.btpId, QString("0x01020304"));
        QCOMPARE(device.reportedInfo.size(), 1);
        QVERIFY(device.peerOnline);
        QCOMPARE(device.peerBootId, 7u);
    };
    checkLive(grid.devices().first());
    checkLive(cardFor(grid, id)->device());
    checkLive(updates.at(0).at(0).value<Device>());
    QCOMPARE(grid.devices().first().peerPassword, QString("right"));

    grid.undoStack()->undo();
    checkLive(grid.devices().first());
    QVERIFY(grid.devices().first().peerPassword.isEmpty());
}

void TestDevicesGrid::undoingAnEditKeepsWhatWasLearnedSince() {
    DevicesGrid grid;
    const QString id = grid.addDevice(makeDevice("Robot"));
    Device renamed = grid.devices().first();
    renamed.name = "Renamed";
    grid.updateDevice(renamed);
    grid.setDeviceBlePeerUuid(id, "0x01020304");
    grid.setDeviceTcpFallbackHost(id, "robot.local", "192.168.0.7");

    grid.undoStack()->undo();
    QCOMPARE(grid.devices().first().name, QString("Robot"));
    QCOMPARE(grid.devices().first().blePeerUuid, QString("0x01020304"));
    QCOMPARE(grid.devices().first().tcpFallbackHost, QString("192.168.0.7"));

    // An address typed by hand is an edit like any other.
    Device typed = grid.devices().first();
    typed.tcpFallbackHost = "192.168.0.9";
    grid.updateDevice(typed);
    QCOMPARE(grid.devices().first().tcpFallbackHost, QString("192.168.0.9"));
    grid.undoStack()->undo();
    QCOMPARE(grid.devices().first().tcpFallbackHost, QString("192.168.0.7"));
}

void TestDevicesGrid::undoingARemovalStartsDisconnected() {
    DevicesGrid grid;
    const QString id = grid.addDevice(makeDevice("Robot"));
    grid.setDeviceConnected(id, true);
    grid.setDeviceKeyRejected(id, true);
    grid.setDeviceIdentity(id, "BTP/1", "0x01020304");
    grid.removeDevice(id);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // its card

    grid.undoStack()->undo();
    QCOMPARE(grid.devices().size(), 1);
    QVERIFY(!grid.devices().first().connected);
    QVERIFY(!grid.devices().first().keyRejected);
    QVERIFY(grid.devices().first().btpId.isEmpty());
    QVERIFY(!cardFor(grid, id)->device().connected);
}

void TestDevicesGrid::connectButtonFollowsStateAndIntent() {
    DevicesGrid grid;
    Device device = makeDevice("Alpha");
    const QString id = grid.addDevice(device);
    auto* button = cardFor(grid, id)->findChild<QPushButton*>("deviceConnectButton");
    QVERIFY(button);
    QCOMPARE(button->text(), QString("Connect"));
    QVERIFY(!button->isEnabled());  // nothing to dial yet

    device.id = id;
    device.transportType = TransportType::Tcp;
    device.tcpHost = "robot.local";
    grid.updateDevice(device);
    QVERIFY(button->isEnabled());

    // Offline but still being retried: the button stops that.
    grid.setDeviceConnectionWanted(id, true);
    QCOMPARE(button->text(), QString("Stop"));
    grid.setDeviceConnected(id, true);
    QCOMPARE(button->text(), QString("Disconnect"));

    QSignalSpy toggled(&grid, &DevicesGrid::connectToggleRequested);
    button->click();
    QCOMPARE(toggled.size(), 1);
    QCOMPARE(toggled.first().first().toString(), id);

    grid.setDeviceConnectionWanted(id, false);
    grid.setDeviceConnected(id, false);
    QCOMPARE(button->text(), QString("Connect"));
}

void TestDevicesGrid::addDeviceReturnsUsableIdAndOrdersLeftToRightThenWraps() {
    DevicesGrid grid;
    // Both dimensions <= 849 so gutter() clamps to its 8px floor
    // deterministically (see kMinGutter/kGutterFraction in
    // devicesgrid.cpp) no matter the exact rounding: 600 * 0.01 = 6, below
    // the floor either way. At an 8px gutter, kDeviceCardSize (260x212)
    // gives a 268px row pitch; 600 - 8 = 592px usable width fits exactly 2
    // cards per row (2*268=536 <= 592 < 3*268=804).
    grid.resize(600, 600);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    const QString idA = grid.addDevice(makeDevice("Alpha"));
    QVERIFY(!idA.isEmpty());
    const QString idB = grid.addDevice(makeDevice("Bravo"));
    const QString idC = grid.addDevice(makeDevice("Charlie"));
    QVERIFY(idA != idB && idB != idC);

    QCOMPARE(grid.devices().size(), 3);

    DeviceCard* cardA = cardFor(grid, idA);
    DeviceCard* cardB = cardFor(grid, idB);
    DeviceCard* cardC = cardFor(grid, idC);
    QVERIFY(cardA && cardB && cardC);

    QCOMPARE(cardA->geometry(), QRect(8, 8, 260, 212));
    QCOMPARE(cardB->geometry(), QRect(276, 8, 260, 212));
    QCOMPARE(cardC->geometry(), QRect(8, 228, 260, 212));  // wraps to row 2
}

void TestDevicesGrid::removeDeviceCompactsRemainingLayout() {
    DevicesGrid grid;
    grid.resize(600, 600);  // same layout math as the test above
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    const QString idA = grid.addDevice(makeDevice("Alpha"));
    const QString idB = grid.addDevice(makeDevice("Bravo"));
    const QString idC = grid.addDevice(makeDevice("Charlie"));

    grid.removeDevice(idB);  // middle entry -- proves compaction, not just erase

    QCOMPARE(grid.devices().size(), 2);
    for (const Device& device : grid.devices()) {
        QVERIFY(device.id != idB);
    }
    // Not asserting the removed card is gone from findChildren() here --
    // it's cleaned up via deleteLater() (see DevicesGrid::removeDevice()),
    // which only actually runs once the event loop gets a turn.

    DeviceCard* cardA = cardFor(grid, idA);
    DeviceCard* cardC = cardFor(grid, idC);
    QVERIFY(cardA && cardC);

    // idC re-flows from row 2, col 0 into idB's old row 1, col 1 slot --
    // no gap left where idB used to be.
    QCOMPARE(cardA->geometry(), QRect(8, 8, 260, 212));
    QCOMPARE(cardC->geometry(), QRect(276, 8, 260, 212));
}

void TestDevicesGrid::updateDeviceRefreshesCardData() {
    DevicesGrid grid;
    const QString id = grid.addDevice(makeDevice("Alpha"));

    Device updated = grid.devices().first();
    updated.name = "Alpha Renamed";
    updated.description = "Updated description";
    grid.updateDevice(updated);

    DeviceCard* card = cardFor(grid, id);
    QVERIFY(card != nullptr);
    QCOMPARE(card->device().name, QString("Alpha Renamed"));
    QCOMPARE(card->device().description, QString("Updated description"));

    // updateDevice() must not disturb the other entries/order -- only one
    // device exists here, but check the model itself reflects the edit too.
    QCOMPARE(grid.devices().size(), 1);
    QCOMPARE(grid.devices().first().name, QString("Alpha Renamed"));
}

void TestDevicesGrid::cardFallsBackToCachedInfoOnlyWhileNothingLiveIsReported() {
    DevicesGrid grid;
    Device device;
    device.name = "Robot";
    const QString id = grid.addDevice(device);
    DeviceCard* card = cardFor(grid, id);
    QVERIFY(card);
    QVERIFY(card->cachedInfo().isEmpty());

    int lookups = 0;
    grid.setCachedDescriptionProvider([&lookups](const QString&) {
        ++lookups;
        CachedDeviceDescription cached;
        cached.info = {{"fw_version", "Firmware", "1dd9fc5"}};
        return cached;
    });
    // Setting the provider fills the existing, offline card.
    QCOMPARE(card->cachedInfo().size(), 1);
    QCOMPARE(card->cachedInfo().at(0).value, QString("1dd9fc5"));

    // Live info: the cache is not even looked up.
    const int before = lookups;
    grid.setDeviceReportedInfo(id, {{"fw_version", "Firmware", "abc1234"}});
    QCOMPARE(lookups, before);
    QVERIFY(card->cachedInfo().isEmpty());
    QCOMPARE(card->device().reportedInfo.at(0).value, QString("abc1234"));

    // Dropped connection: back to the cache.
    grid.setDeviceReportedInfo(id, {});
    QCOMPARE(card->cachedInfo().size(), 1);
}

void TestDevicesGrid::clickSelectsCardAndReplacesPreviousSelection() {
    DevicesGrid grid;
    grid.resize(600, 600);  // same layout math as the tests above
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    const QString idA = grid.addDevice(makeDevice("Alpha"));
    const QString idB = grid.addDevice(makeDevice("Bravo"));
    DeviceCard* cardA = cardFor(grid, idA);
    DeviceCard* cardB = cardFor(grid, idB);
    QVERIFY(cardA && cardB);
    QCOMPARE(grid.selectedCount(), 0);

    QSignalSpy selectionSpy(&grid, &DevicesGrid::selectionChanged);
    // Header point away from the gear button (top-right corner) -- same safe
    // spot test_dashboardgrid.cpp's ctrlClickTogglesSelectionAndWholeGroupAsUnit
    // clicks on DashboardCell.
    const QPoint headerPoint(10, 10);

    QTest::mouseClick(cardA, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QCOMPARE(grid.selectedCount(), 1);
    QVERIFY(cardA->isSelected());
    QVERIFY(!cardB->isSelected());
    QCOMPARE(selectionSpy.count(), 1);

    // DevicesGrid has no Ctrl-click multi-select like DashboardGrid --
    // clicking a second card always replaces the selection.
    QTest::mouseClick(cardB, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QCOMPARE(grid.selectedCount(), 1);
    QVERIFY(!cardA->isSelected());
    QVERIFY(cardB->isSelected());
    QCOMPARE(selectionSpy.count(), 2);
}

void TestDevicesGrid::removeSelectedRemovesTheSelectedDevice() {
    DevicesGrid grid;
    grid.resize(600, 600);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    const QString idA = grid.addDevice(makeDevice("Alpha"));
    const QString idB = grid.addDevice(makeDevice("Bravo"));
    DeviceCard* cardB = cardFor(grid, idB);
    QVERIFY(cardB);
    QTest::mouseClick(cardB, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QCOMPARE(grid.selectedCount(), 1);

    grid.removeSelected();

    QCOMPARE(grid.devices().size(), 1);
    QCOMPARE(grid.devices().first().id, idA);
    QCOMPARE(grid.selectedCount(), 0);

    // No-op once nothing is selected -- must not touch the remaining device.
    grid.removeSelected();
    QCOMPARE(grid.devices().size(), 1);
}

void TestDevicesGrid::removeDeviceClearsSelectionIfRemovedDeviceWasSelected() {
    DevicesGrid grid;
    grid.resize(600, 600);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    const QString idA = grid.addDevice(makeDevice("Alpha"));
    DeviceCard* cardA = cardFor(grid, idA);
    QVERIFY(cardA);
    QTest::mouseClick(cardA, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QCOMPARE(grid.selectedCount(), 1);

    QSignalSpy selectionSpy(&grid, &DevicesGrid::selectionChanged);
    grid.removeDevice(idA);  // removed directly, not via removeSelected()
    QCOMPARE(grid.selectedCount(), 0);
    QCOMPARE(selectionSpy.count(), 1);
}

void TestDevicesGrid::toJsonFromJsonRoundTripsTheWholeList() {
    DevicesGrid grid;
    Device alpha = makeDevice("Alpha");
    alpha.portName = "COM3";
    alpha.baudRate = 115200;
    const QString idA = grid.addDevice(alpha);
    const QString idB = grid.addDevice(makeDevice("Bravo"));

    const QJsonObject saved = grid.toJson();

    DevicesGrid restored;
    restored.fromJson(saved);

    QCOMPARE(restored.devices().size(), 2);
    QCOMPARE(restored.devices().at(0).id, idA);
    QCOMPARE(restored.devices().at(0).name, QString("Alpha"));
    QCOMPARE(restored.devices().at(0).portName, QString("COM3"));
    QCOMPARE(restored.devices().at(0).baudRate, 115200);
    QCOMPARE(restored.devices().at(1).id, idB);
}

void TestDevicesGrid::fromJsonReplacesRatherThanMerges() {
    DevicesGrid grid;
    grid.addDevice(makeDevice("Stale"));

    Device fresh = makeDevice("Fresh");
    fresh.id = "fixed-id-for-this-test";
    QJsonObject saved;
    saved["devices"] = QJsonArray{deviceToJson(fresh)};

    grid.fromJson(saved);

    QCOMPARE(grid.devices().size(), 1);
    QCOMPARE(grid.devices().first().name, QString("Fresh"));
}

// Deleting a hub that other devices ride is refused, not cascaded.
//
// A cascade would be one undo step that quietly destroys several devices
// along with every chart binding pointing at them, and the person clicking
// delete on the dongle is usually not asking to lose the robots configured
// behind it. Refusing names what depends on it and lets them decide -- and
// the naming matters: "it has children" would leave them hunting.
void TestDevicesGrid::removingAHubWithChildrenIsRefusedAndExplained() {
    DevicesGrid grid;

    Device hub;
    hub.id = "dongle-0";
    hub.name = "Bench dongle";
    const QString hubId = grid.addDevice(hub);

    Device child;
    child.id = "robot-a";
    child.name = "Robot A";
    child.transportType = TransportType::HubChannel;
    child.parentDeviceId = hubId;
    child.peerSourceId = 0x0A0A0A0Au;
    grid.addDevice(child);

    QCOMPARE(grid.childDeviceIds(hubId), QStringList{QStringLiteral("robot-a")});

    QSignalSpy blocked(&grid, &DevicesGrid::removeBlockedByChildren);
    QSignalSpy removed(&grid, &DevicesGrid::deviceRemoved);

    grid.removeDevice(hubId);

    QCOMPARE(blocked.count(), 1);
    QCOMPARE(removed.count(), 0);
    QCOMPARE(grid.devices().size(), 2);  // nothing was destroyed
    // The explanation carries the child's NAME, not its id.
    QCOMPARE(blocked.at(0).at(1).toStringList(), QStringList{QStringLiteral("Robot A")});

    // Remove the child first and the hub becomes removable, with no special
    // action needed to "unblock" it.
    grid.removeDevice("robot-a");
    QCOMPARE(grid.devices().size(), 1);
    grid.removeDevice(hubId);
    QCOMPARE(grid.devices().size(), 0);
}

QTEST_MAIN(TestDevicesGrid)
#include "test_devicesgrid.moc"
