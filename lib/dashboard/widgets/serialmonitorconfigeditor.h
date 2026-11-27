#pragma once

#include <QVector>

#include "dashboard/widgetconfigeditor.h"

class QComboBox;
class QVBoxLayout;

namespace traceview {

// Settings for SerialMonitorWidget: its tabs, each a device its terminal
// talks to, as { "tabs": [ { "deviceId": ... } ] }. A bare "deviceId" is
// one tab.
class SerialMonitorConfigEditor : public WidgetConfigEditor {
    Q_OBJECT

public:
    explicit SerialMonitorConfigEditor(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    QJsonObject config() const override;
    void setAvailableDevices(const QVector<DeviceOption>& devices) override;

private:
    void rebuildRows(const QStringList& deviceIds);
    void addRowWidget(const QString& deviceId);
    QStringList currentDeviceIds() const;
    void onStructureChanged();  // rebuild + emit
    void onPickChanged();       // just emit

    bool m_updating = false;
    QVBoxLayout* m_rowsLayout = nullptr;
    QVector<QComboBox*> m_deviceCombos;
    QVector<DeviceOption> m_devices;
};

}  // namespace traceview
