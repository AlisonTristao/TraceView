#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <functional>

namespace traceview {

class DashboardGrid;
class DashboardWidget;
class DeviceConnection;
class RobotLogWidget;
class SerialMonitorWidget;

// Wires control, serial monitor and robot log widgets to the device in
// their config ("deviceId"), resolved on every send.
//
// Controls: sendRequested() goes through Backend::sendCommand() (a
// COMMAND_REQUEST; a no-op on USB HID), except on a dongle's serial port,
// its console, where it is typed into the terminal with the line terminator.
//
// Serial monitor and robot log have one tab per device. The monitor's
// terminalInput(deviceId, bytes) goes to that device's sendTerminalIn();
// inbound, one terminalDataReceived/logReceived connection per bound
// device, rebuilt by rewireMonitorInbound()/rewireLogInbound() when the
// tabs change. refreshTerminalWiring() redoes all inbound wiring.
class SerialWidgetBridge : public QObject {
    Q_OBJECT

public:
    SerialWidgetBridge(DashboardGrid* grid,
                       std::function<DeviceConnection*(const QString&)> deviceConnectionFor,
                       QObject* parent = nullptr);

    // Re-derives every wired serial monitor's inbound connections from its
    // current tab list. Outbound wiring needs no equivalent -- it's resolved
    // fresh on every send, see the class comment.
    void refreshTerminalWiring();

    // deviceId -> display name, for the monitors' tab labels. Pushed by
    // MainWindow on every device add/remove/rename.
    void setDeviceNames(const QHash<QString, QString>& namesById);

    // Backend::sendCommand(), or the terminal (Backend::sendTerminalIn() plus
    // the line terminator) on a dongle's serial port -- see the class comment
    // above. Public for the
    // AI assistant's send_command, which sends exactly what a button would.
    static void sendControlCommand(DeviceConnection* connection, const QByteArray& command);

private:
    void wireWidget(DashboardWidget* widget);
    DeviceConnection* deviceConnectionForWidget(DashboardWidget* widget) const;
    // Tears down `monitor`'s inbound connections and rebuilds one per distinct
    // non-empty device id in monitor->tabDeviceIds().
    void rewireMonitorInbound(SerialMonitorWidget* monitor);
    // Tears down `widget`'s inbound connections and rebuilds one per distinct
    // non-empty device id in widget->tabDeviceIds() -- same shape as
    // rewireMonitorInbound(), just feedDevice() taking the LOG fields instead
    // of raw bytes.
    void rewireLogInbound(RobotLogWidget* widget);

    DashboardGrid* m_grid;
    std::function<DeviceConnection*(const QString&)> m_deviceConnectionFor;
    // Every serial monitor wired so far -> its live inbound connections (one
    // per distinct bound device). The key set also enumerates the monitors
    // for refreshTerminalWiring()/the device-meta pushes.
    QHash<SerialMonitorWidget*, QList<QMetaObject::Connection>> m_monitorInbound;
    // Every robot log widget wired so far -> its live inbound connections
    // (one per distinct bound device), same shape as m_monitorInbound.
    QHash<RobotLogWidget*, QList<QMetaObject::Connection>> m_logInbound;

    QHash<QString, QString> m_deviceNames;
};

}  // namespace traceview
