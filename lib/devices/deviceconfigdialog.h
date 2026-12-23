#pragma once

#include <QDialog>
#include <QStringList>

#include "devices/device.h"
#include "telemetry/catalogtopicinfo.h"

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QToolButton;

namespace traceview {

class DeviceLinksTable;
class RobotLinksPanel;

// Edits one Device: its links and connection settings, OTA address, and the
// read-only "Reported by device" and "Reported catalog" sections. Read back
// with result() after Accepted.
class DeviceConfigDialog : public QDialog {
    Q_OBJECT

public:
    explicit DeviceConfigDialog(const Device& initial, QWidget* parent = nullptr);

    // The initial Device with the edited fields replaced; id, commType and
    // live fields pass through.
    Device result() const;

    // Refills the ports, keeping the current text even if not listed (an
    // unplugged device keeps its port). Called up front and on
    // refreshPortsRequested().
    void setAvailablePorts(const QVector<SerialPortOption>& ports);

    // Adds or updates one live scan result, de-duplicated by address,
    // without touching the current text.
    void addDiscoveredBleDevice(const QString& name, const QString& address);

    // As setAvailablePorts(), for USB HID devices (keeps usbPath).
    void setAvailableUsbDevices(const QVector<UsbDeviceOption>& devices);

    // Possible hub parents as (id, name); the caller excludes this device
    // and cycles. A configured parent not listed keeps a placeholder.
    void setAvailableParentDevices(const QVector<QPair<QString, QString>>& parents);

    // Fills "Reported catalog" from Backend::catalogTopics().
    void setCatalogTopics(const QVector<CatalogTopicInfo>& topics);

    // Live update after Connect; also updates m_device so OK keeps it.
    void setReportedIdentity(const QString& btpVersion, const QString& btpId);

    // As setReportedIdentity(), for the address mDNS last gave
    // (Device::tcpFallbackHost/tcpFallbackOwner). What the user typed stays.
    void setTcpFallback(const QString& address, const QString& owner);
    // As setReportedIdentity(), for source_info (empty on disconnect).
    void setReportedInfo(const QVector<DeviceInfoRecord>& info);

    // The cached description, shown marked as saved where nothing live has
    // arrived. Never copied into m_device.
    void setCachedDescription(const QVector<CatalogTopicInfo>& topics,
                              const QVector<DeviceInfoRecord>& info);

    // Refreshes the read-only status line the same way, and for the same
    // reason -- see setReportedIdentity() above.
    void setConnectionStatus(bool connected);

    // The hub's reported peers, refreshed on a timer while open. Keeps the
    // current text (a robot not heard yet stays valid).
    void setAvailableHubPeers(const QVector<HubPeer>& peers);

    // Device::id of whichever entry is currently selected in "Through
    // device" -- what the caller polls setAvailableHubPeers() for. Empty
    // when nothing is selected yet.
    QString currentParentDeviceId() const;

signals:
    // The owner answers with setAvailablePorts() (no QSerialPort here).
    void refreshPortsRequested();
    // Same reasoning as refreshPortsRequested() above, for the USB device
    // combo -- traceview_devices doesn't depend on hidapi either.
    void refreshUsbDevicesRequested();
    // The owner scans and calls addDiscoveredBleDevice() (no Bluetooth here).
    void scanBleRequested(bool start);
    // Connect: the owner applies result() as on OK; the dialog stays open.
    void applyRequested();

private:
    // Shows the rows under the connections table that only some link types
    // need: the password (TCP/BLE/Hub), the terminator (Serial), this
    // device's id (Hub).
    void updateConnectionRows();

    Device m_device;

    QLineEdit* m_nameEdit = nullptr;

    // Every way to reach the device -- row 1 is the primary link, the rest
    // Device::extraLinks. See DeviceLinksTable.
    DeviceLinksTable* m_linksTable = nullptr;
    // The simple view of the same links: one robot name, one checkbox per
    // kind of link. See RobotLinksPanel.
    RobotLinksPanel* m_linksPanel = nullptr;
    // The device-wide rows under the table.
    QFormLayout* m_connectionLayout = nullptr;
    int m_lineTerminatorRowIndex = -1;
    int m_childSourceIdRowIndex = -1;
    int m_peerPasswordRowIndex = -1;
    int m_cachePasswordRowIndex = -1;
    QComboBox* m_lineTerminatorCombo = nullptr;
    // This device's own source_id (hubChannelSourceId()).
    QLabel* m_childSourceIdLabel = nullptr;
    QLineEdit* m_peerPasswordEdit = nullptr;
    QCheckBox* m_cachePasswordCheck = nullptr;

    QLabel* m_statusLabel = nullptr;

    // OTA: its own Wi-Fi/HTTP channel, whatever the transport.
    QLineEdit* m_otaAddressEdit = nullptr;
    // "Use reported": fills the address with the reported "ota_endpoint".
    QToolButton* m_useReportedOtaButton = nullptr;
    QString m_reportedOtaEndpoint;
    void updateReportedOtaHint();
    // Redraw the catalog list / info label from live data, else the cache.
    void renderCatalog();
    void renderReportedInfo();

    // Read-only: populated from m_device.btpVersion/btpId (the last
    // HELLO_RESULT), never written back to the device in result().
    QLineEdit* m_btpVersionEdit = nullptr;
    // m_device.reportedInfo, one "label: value" line each.
    QLabel* m_reportedInfoLabel = nullptr;
    QLineEdit* m_btpIdEdit = nullptr;

    // Read-only, populated by setCatalogTopics() -- see that method's own
    // comment. Plain text (not a QListWidget) so the catalog can be shown as
    // indented, JSON-like text rather than one truncated line per topic.
    QPlainTextEdit* m_catalogList = nullptr;

    // Last setCatalogTopics(), and setCachedDescription()'s fallback.
    QVector<CatalogTopicInfo> m_liveTopics;
    QVector<CatalogTopicInfo> m_cachedTopics;
    QVector<DeviceInfoRecord> m_cachedInfo;
};

}  // namespace traceview
