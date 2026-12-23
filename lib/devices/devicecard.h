#pragma once

#include <QRect>
#include <QSize>
#include <QString>
#include <QWidget>

#include "devices/device.h"

class QPushButton;

namespace traceview {

// Every card's fixed size.
inline const QSize kDeviceCardSize(260, 212);

// One device's card, painted like DashboardCell's header but fixed in size
// and place. Clicks only emit signals; DevicesGrid handles selection and
// dialogs.
class DeviceCard : public QWidget {
    Q_OBJECT

public:
    explicit DeviceCard(QWidget* parent = nullptr);

    void setDevice(const Device& device);

    // What the device reported on its last connection (the manifest cache's
    // source_info), drawn dimmed in place of Device::reportedInfo while that
    // is empty -- so a disconnected card is not blank. DevicesGrid supplies
    // it; the card never reads the cache itself.
    void setCachedInfo(const QVector<DeviceInfoRecord>& info);
    const QVector<DeviceInfoRecord>& cachedInfo() const {
        return m_cachedInfo;
    }
    // The device has a script that is not running: the script icon turns to
    // the warning colour and the card says so. Set by MainWindow (through
    // DevicesGrid), which owns the script runtimes.
    void setScriptOff(bool off);
    bool isScriptOff() const {
        return m_scriptOff;
    }
    const Device& device() const {
        return m_device;
    }

    // Selection is owned by DevicesGrid (single source of truth, same split
    // as DashboardCell/DashboardGrid) -- this just reflects it visually and
    // reports click intent via selectRequested().
    void setSelected(bool selected);
    bool isSelected() const {
        return m_selected;
    }

    // Whether the app is keeping this device online or trying to: a device in
    // a retry loop is offline and still wanted, and its button must stop it.
    // Kept apart from Device, which carries no connection intent.
    void setConnectionWanted(bool wanted);
    bool isConnectionWanted() const {
        return m_connectionWanted;
    }

signals:
    void configRequested(const QString& deviceId);
    // Emitted on a click on the script icon, just left of the gear -- opens
    // this device's DiagramScriptRuntime script editor (see MainWindow,
    // which owns that runtime; this card knows nothing about it).
    void scriptRequested(const QString& deviceId);
    // Emitted on a click on the TraceKit icon, left of the script icon --
    // shown only for a device whose manifest says it runs TraceKit. Opens
    // its TraceKitDialog (settings, Wi-Fi, actions).
    void toolsRequested(const QString& deviceId);
    // Emitted on a plain click anywhere on the card except the gear button.
    // DevicesGrid owns turning this into an actual selection change.
    void selectRequested(const QString& deviceId);
    // A click on the Connect/Stop/Disconnect button or on the status dot.
    // Both follow setDevice() and setConnectionWanted(), never the click.
    void connectToggleRequested(const QString& deviceId);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    QRect headerRect() const;
    // Same right-aligned corner placement math as DashboardCell::gearButtonRect().
    QRect gearButtonRect() const;
    // Immediately left of the gear, same size -- the script icon.
    QRect scriptButtonRect() const;
    // Left of the script icon, same size; only while hasTools().
    QRect toolsButtonRect() const;
    bool hasTools() const;
    // Fixed geometry (doesn't depend on paint-time text layout) so both
    // paintEvent() and mousePressEvent() share one source of truth.
    QRect statusDotRect() const;
    // Label, enabled state and place (bottom right) of m_connectButton.
    void refreshConnectButton();

    Device m_device;
    QVector<DeviceInfoRecord> m_cachedInfo;
    QPushButton* m_connectButton;
    bool m_connectionWanted = false;
    bool m_selected = false;
    bool m_scriptOff = false;
};

}  // namespace traceview
