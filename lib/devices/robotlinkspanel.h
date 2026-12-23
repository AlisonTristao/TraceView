#pragma once

#include <QPair>
#include <QString>
#include <QVector>
#include <QWidget>

#include "devices/device.h"

class QCheckBox;
class QComboBox;
class QLineEdit;
class QToolButton;

namespace traceview {

// The simple view of the links: a robot name and one checkbox row per link
// kind, its target "Automatic" by default (found by name). DeviceLinksTable
// is the advanced view of the same list. Each row edits the first link of
// its type; ticking adds one in canonical order (Serial, USB, TCP, BLE, Hub).
class RobotLinksPanel : public QWidget {
    Q_OBJECT

public:
    RobotLinksPanel(const QString& robotName, const QVector<DeviceLink>& links,
                    QWidget* parent = nullptr);

    QString robotName() const;
    // Shows `links` (the advanced table was edited). Does not emit.
    void setLinks(const QVector<DeviceLink>& links);

    // A name the robot combo offers -- a USB product name, a BLE
    // advertisement, a robot a hub reported, the name the device itself
    // reported. Duplicates are ignored.
    void addRobotNameCandidate(const QString& name);
    void setAvailablePorts(const QVector<SerialPortOption>& ports);
    void addDiscoveredBleDevice(const QString& name, const QString& address);
    void setAvailableParentDevices(const QVector<QPair<QString, QString>>& parents);
    void setAvailableHubPeers(const QVector<HubPeer>& peers);
    // Device::tcpFallbackHost and the host it belongs to, edited in the field
    // under the TCP row. Shown only while the TCP row still targets that host.
    // Ignored once the user typed an address of their own.
    void setTcpFallback(const QString& address, const QString& owner);
    QString tcpFallbackHost() const;
    QString tcpFallbackOwner() const;

signals:
    void linksEdited(const QVector<DeviceLink>& links);
    void refreshPortsRequested();
    void scanBleRequested(bool start);

private:
    struct Row {
        TransportType type = TransportType::Serial;
        QCheckBox* check = nullptr;
        QComboBox* combo = nullptr;  // editable; entry 0 = Automatic
    };

    int indexOfType(TransportType type) const;
    void refreshRows();
    void refreshRow(Row& row);
    void fillCombo(Row& row);
    void onCheckToggled(Row& row, bool on);
    void onTargetEdited(Row& row);
    void emitEdited();
    // The host the TCP row targets right now.
    QString tcpHost() const;
    void showTcpFallback();

    QVector<DeviceLink> m_links;
    QVector<Row> m_rows;
    QVector<SerialPortOption> m_ports;
    QVector<QPair<QString, QString>> m_bleDevices;  // (name, address)
    QVector<QPair<QString, QString>> m_parents;     // (id, name)

    QComboBox* m_nameCombo = nullptr;
    QToolButton* m_searchButton = nullptr;
    QLineEdit* m_tcpFallbackEdit = nullptr;
    QString m_tcpFallback;
    QString m_tcpFallbackOwner;
    bool m_refreshing = false;
};

}  // namespace traceview
