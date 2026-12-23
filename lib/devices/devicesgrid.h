#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUndoStack>
#include <QVector>
#include <QWidget>
#include <functional>

#include "devices/device.h"
#include "telemetry/catalogtopicinfo.h"
#include "telemetry/deviceinforecord.h"

namespace traceview {

class DeviceCard;
class AddDeviceCommand;
class RemoveDeviceCommand;
class UpdateDeviceCommand;

// What a device described on its last connection, read back from the
// manifest cache -- see DevicesGrid::setCachedDescriptionProvider().
struct CachedDeviceDescription {
    QVector<CatalogTopicInfo> topics;
    QVector<DeviceInfoRecord> info;
};

// Auto-flow grid of fixed-size DeviceCards in m_devices order, re-flowed on
// resize and on every add/remove. Opens DeviceConfigDialog itself.
class DevicesGrid : public QWidget {
    Q_OBJECT

    friend class AddDeviceCommand;
    friend class RemoveDeviceCommand;
    friend class UpdateDeviceCommand;

public:
    explicit DevicesGrid(QWidget* parent = nullptr);

    // Appends (generating an id if empty) and returns the id. Undoable.
    QString addDevice(const Device& device);
    // Undoable. Clears the selection if it was selected.
    void removeDevice(const QString& id);
    // Ids of the hub-channel devices that ride `id` as their parent. Empty
    // for a device nothing rides, which is every device until someone
    // configures a hub channel.
    QStringList childDeviceIds(const QString& id) const;
    // A user edit, undoable. The live fields of `device` are ignored: that
    // state goes through the setDevice*() mirrors below, which are not
    // undoable.
    void updateDevice(const Device& device);
    // Live mirror, not undoable. Emits deviceLiveStateChanged(), not
    // deviceUpdated().
    void setDeviceConnected(const QString& id, bool connected);
    // Connection intent, for the card's button (DeviceCard::
    // setConnectionWanted()). Emits nothing.
    void setDeviceConnectionWanted(const QString& id, bool wanted);
    // Device::keyRejected, live state like setDeviceConnected().
    void setDeviceKeyRejected(const QString& id, bool rejected);
    // Device::recoveryAddress, live state like setDeviceKeyRejected().
    void setDeviceRecovery(const QString& id, const QString& address);
    // Learns Device::tcpFallbackHost from a successful mDNS lookup. Persisted
    // like setDeviceBlePeerUuid(), and like it bypasses the undo stack.
    void setDeviceTcpFallbackHost(const QString& id, const QString& host, const QString& address);
    // Device::tcpPeerId/tcpPeerHost, kept the same way. Unlike the BLE
    // identity it is replaced when another robot answers (MainWindow warns).
    void setDeviceTcpPeer(const QString& id, const QString& host, const QString& peerId);
    // Live mirror of Backend::deviceIdentified; empty on disconnect.
    void setDeviceIdentity(const QString& id, const QString& btpVersion, const QString& btpId);
    // Live mirror of Device::activeLink. No deviceUpdated(): MainWindow is
    // the one switching.
    void setDeviceActiveLink(const QString& id, int activeLink);
    // Learns a direct BLE device's stable identity the first time HELLO_RESULT
    // reports one (a platform address is only a hint). Persisted, unlike the
    // other live mirrors, but not undoable. Never overwrites a known identity
    // with a different one (MainWindow warns instead).
    void setDeviceBlePeerUuid(const QString& id, const QString& peerUuid);
    // Live mirror of the hub child presence verdict (Device::peerOnline).
    // No deviceUpdated(): that would re-apply the transport every second.
    void setDevicePeerState(const QString& id, bool peerOnline, bool peerPresenceKnown,
                            quint32 peerBootId, qint8 peerRssi, quint32 peerRttMs);
    // Live mirror of Backend::deviceInfoReported, no deviceUpdated(). Also
    // refreshes an open dialog (deviceReportedInfoChanged()).
    void setDeviceReportedInfo(const QString& id, const QVector<DeviceInfoRecord>& info);
    // DeviceCard::setScriptOff(). Not part of Device: undo must not bring an
    // old value back.
    void setDeviceScriptOff(const QString& id, bool off);
    // Makes an open config dialog re-pull its catalog (MainWindow calls it on
    // Backend::catalogChanged, which comes after the handshake). Not through
    // deviceUpdated, which would re-apply the connection.
    void notifyCatalogChanged(const QString& id);

    QVector<Device> devices() const {
        return m_devices;
    }

    // 0 or 1: single selection.
    int selectedCount() const {
        return m_selectedId.isEmpty() ? 0 : 1;
    }
    // No-op if nothing is selected. Undoable (see removeDevice() above).
    void removeSelected();

    QUndoStack* undoStack() const {
        return m_undoStack;
    }

    // The "devices" array of deviceToJson() objects. fromJson() replaces the
    // list (deviceAdded() fires for each) and bypasses the undo stack.
    QJsonObject toJson() const;
    void fromJson(const QJsonObject& object);

    // Providers injected by MainWindow, since this library depends on none
    // of QSerialPort, hidapi, the protocol or Bluetooth. Each may stay unset
    // (the dialog then shows nothing for it).
    void setPortListProvider(std::function<QVector<SerialPortOption>()> provider) {
        m_portListProvider = std::move(provider);
    }

    void setUsbDeviceListProvider(std::function<QVector<UsbDeviceOption>()> provider) {
        m_usbDeviceListProvider = std::move(provider);
    }

    // A device's announced catalog, for its dialog.
    void setTopicCatalogProvider(
        std::function<QVector<CatalogTopicInfo>(const QString&)> provider) {
        m_topicCatalogProvider = std::move(provider);
    }

    // A device's cached manifest, shown by its dialog and card while nothing
    // live has arrived. Setting it refreshes every card.
    void setCachedDescriptionProvider(
        std::function<CachedDeviceDescription(const QString&)> provider);

    // A hub's live hub.peers, polled while a dialog is open.
    void setHubPeerListProvider(std::function<QVector<HubPeer>(const QString&)> provider) {
        m_hubPeerListProvider = std::move(provider);
    }

    // Starts/stops a BLE scan for the dialog's Scan toggle.
    void setBleScanToggleHandler(std::function<void(bool)> handler) {
        m_bleScanToggleHandler = std::move(handler);
    }
    // (name, address) of every peripheral seen by the scan, polled while a
    // dialog is open.
    void setBleDeviceListProvider(std::function<QVector<QPair<QString, QString>>()> provider) {
        m_bleDeviceListProvider = std::move(provider);
    }

signals:
    void selectionChanged();
    // On every mutation, undo/redo included, so MainWindow can keep each
    // DeviceConnection in step.
    void deviceAdded(const Device& device);
    void deviceRemoved(const QString& id);
    void deviceUpdated(const Device& device);
    // Observed live state (connected, identity), apart from deviceUpdated
    // (a user edit): only an edit may lift the dialog's reconnect pause.
    void deviceLiveStateChanged(const Device& device);
    // While a config dialog is open, so reconnects with the old settings can
    // wait.
    void configDialogActiveChanged(const QString& deviceId, bool active);
    // Internal: notifyCatalogChanged() to the open dialog.
    void deviceCatalogChanged(const QString& id);
    // Same bridge as deviceCatalogChanged() but for setDeviceReportedInfo() --
    // pushes the source_info block into the open config dialog for `id`.
    void deviceReportedInfoChanged(const QString& id);
    // Bubbled straight from the selected card's DeviceCard::connectToggleRequested
    // -- DevicesGrid has no DeviceConnection of its own to flip, MainWindow does.
    void connectToggleRequested(const QString& deviceId);
    // From DeviceCard; MainWindow opens the editor.
    void scriptRequested(const QString& deviceId);
    // Bubbled from DeviceCard::toolsRequested: MainWindow opens the device's
    // TraceKitDialog, which needs its live connection.
    void toolsRequested(const QString& deviceId);
    // removeDevice() refused: these devices ride it. The owner tells the user.
    void removeBlockedByChildren(const QString& deviceId, const QStringList& childNames);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    // Same spacing scale as DashboardGrid::gutter().
    int gutter() const;
    void relayout();
    int indexOfDevice(const QString& id) const;
    // Pushes m_devices[idx] into its card, plus the cached info it falls back
    // to while the device reports none live.
    void refreshCard(int idx);
    void handleConfigRequested(const QString& deviceId);
    void handleCardSelectRequested(const QString& deviceId);

    // The only mutators of m_devices/m_cards, used by fromJson() and the
    // undo commands.
    void applyInsertDevice(const Device& device, int index);
    void applyRemoveDeviceById(const QString& id);
    // Makes `device` the stored entry, going from the snapshot `replaced`.
    // Both may be older than the entry: its live fields are kept, and so is a
    // field the app learned by itself unless the two snapshots differ in it.
    void applyUpdateDevice(const Device& device, const Device& replaced);

    QVector<Device> m_devices;     // insertion order = display order
    QVector<DeviceCard*> m_cards;  // parallel to m_devices, same order/index
    QString m_selectedId;          // empty when nothing is selected
    std::function<QVector<SerialPortOption>()> m_portListProvider;
    std::function<QVector<UsbDeviceOption>()> m_usbDeviceListProvider;
    std::function<void(bool)> m_bleScanToggleHandler;
    std::function<QVector<QPair<QString, QString>>()> m_bleDeviceListProvider;
    std::function<QVector<CatalogTopicInfo>(const QString&)> m_topicCatalogProvider;
    std::function<CachedDeviceDescription(const QString&)> m_cachedDescriptionProvider;
    std::function<QVector<HubPeer>(const QString&)> m_hubPeerListProvider;
    QUndoStack* m_undoStack;
};

}  // namespace traceview
