#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

#include "dashboard/dashboardwidget.h"

class QStackedWidget;
class QTableView;

namespace traceview {

class RobotLogModel;
class TerminalTabBar;

// Live LOG of one or more robots, one tab per device (TerminalTabBar over a
// RobotLogModel table each), read-only. Laid out like SerialMonitorWidget.
// SerialWidgetBridge feeds each tab's Backend::logReceived() to feedDevice().
class RobotLogWidget : public DashboardWidget {
    Q_OBJECT

public:
    explicit RobotLogWidget(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;

    // The cell header's clear button runs clearLog() -- same corner as a
    // chart's gear, see SerialMonitorWidget.
    HeaderControls headerControls() const override {
        return HeaderControl::Clear;
    }
    void clearChartData() override {
        clearLog();
    }

    // The per-tab device ids, tab order left to right. Empty strings are
    // kept (a tab with no device chosen yet) so indices line up with the tab
    // bar -- same contract as SerialMonitorWidget::tabDeviceIds().
    QStringList tabDeviceIds() const {
        return m_deviceIds;
    }

    // Tab labels: deviceId -> display name. Re-pushed by MainWindow (through
    // SerialWidgetBridge) on every device add/remove/rename.
    void setDeviceNames(const QHash<QString, QString>& namesById);

public slots:
    // One LOG record for `deviceId` -- routed to every tab bound to it
    // (usually one). `severity` is the wire's raw octet (traceview::
    // LogSeverity, protocol/logseverity.h) -- see Backend::logReceived().
    void feedDevice(const QString& deviceId, quint64 timestampUs, quint32 sourceId,
                    quint32 bootId, quint32 sequence, quint8 severity, const QString& message);

    // Clears the currently visible tab's log.
    void clearLog();

signals:
    // The set of tab device ids changed (a config edit) -- SerialWidgetBridge
    // re-derives the inbound wiring.
    void tabsChanged();

private:
    void rebuildTabs(const QStringList& deviceIds);
    void showTab(int index);
    QString labelFor(const QString& deviceId) const;
    void refreshTabLabels();

    TerminalTabBar* m_tabBar = nullptr;
    QStackedWidget* m_stack = nullptr;
    QVector<QTableView*> m_tables;
    QVector<RobotLogModel*> m_models;
    QStringList m_deviceIds;
    QHash<QString, QString> m_deviceNames;
};

}  // namespace traceview
