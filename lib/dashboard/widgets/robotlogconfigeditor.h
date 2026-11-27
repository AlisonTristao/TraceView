#pragma once

#include <QVector>

#include "dashboard/widgetconfigeditor.h"

class QComboBox;
class QVBoxLayout;

namespace traceview {

// Settings for RobotLogWidget: its tabs, each a device whose LOG it shows,
// as { "tabs": [ { "deviceId": ... } ] }. A bare "deviceId" is one tab.
class RobotLogConfigEditor : public WidgetConfigEditor {
    Q_OBJECT

public:
    explicit RobotLogConfigEditor(QWidget* parent = nullptr);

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
