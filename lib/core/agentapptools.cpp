// AgentAppTools, MCP app tools: registration, confirmation gates, app state and signals.

#include "agentapptools.h"

#include "core/agentapptools.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QMessageBox>
#include <QPixmap>
#include <cmath>
#include "agent/toolregistry.h"
#include "core/deviceconnection.h"
#include "core/mainwindow.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/widgetconfigeditor.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"
#include "project/projectstore.h"
#include "project/workspacemanager.h"
#include "theme/dialogpresenter.h"

#include "backend/backend.h"
#include "devices/devicesgrid.h"

#include "agentapptools_p.h"

namespace traceview {

using namespace agentapptools_detail;

void AgentAppTools::registerTools(MainWindow* window, ToolRegistry* registry) {
    registerStateTools(window, registry);
    registerWorkspaceTools(window, registry);
    registerWidgetTools(window, registry);
    registerDashboardViewTools(window, registry);
    registerProjectTools(window, registry);
    registerDeviceTools(window, registry);
    registerDeviceIoTools(window, registry);
    registerOtaTools(window, registry);
    registerTraceKitTools(window, registry);
    registerAppearanceTools(window, registry);
    registerSettingsTools(window, registry);
    registerDiagnosticsTools(window, registry);
}

bool AgentAppTools::confirm(MainWindow* window, const QString& title, const QString& text) {
    AppSettings& settings = AppSettings::instance();
    if (settings.agentAutoApprove()) {
        return true;
    }
    // "Yes to All" is the user granting every later request too -- the same
    // switch as Settings > Connections > AI assistants.
    const auto answer = DialogPresenter::question(
        window, title,
        text + QStringLiteral("\n\n") +
            QCoreApplication::translate(
                "AgentAppTools",
                "\"Yes to All\" allows everything from now on without asking again, firmware "
                "updates, deletions and device scripts included. You can take it back in "
                "Settings > Connections > AI assistants."),
        QMessageBox::Yes | QMessageBox::YesToAll | QMessageBox::No,
        QMessageBox::No);
    if (answer == QMessageBox::YesToAll) {
        settings.setAgentAutoApprove(true);
        return true;
    }
    return answer == QMessageBox::Yes;
}

bool AgentAppTools::allowHardware(MainWindow* window, const QString& what) {
    if (window->m_agentHardwareAllowed || AppSettings::instance().agentAutoApprove()) {
        return true;
    }
    const bool allowed = confirm(
        window, QCoreApplication::translate("AgentAppTools", "AI Assistant"),
        QCoreApplication::translate(
            "AgentAppTools",
            "An AI assistant wants to %1.\n\nAllow it to connect devices and send them commands "
            "until AI assistant access is turned off or TraceView closes?")
            .arg(what));
    // After "Yes to All" the setting alone grants it, so that turning the
    // setting off brings the question back.
    window->m_agentHardwareAllowed = allowed && !AppSettings::instance().agentAutoApprove();
    return allowed;
}

void AgentAppTools::registerStateTools(MainWindow* window, ToolRegistry* registry) {
    AgentTool state;
    state.name = "get_app_state";
    state.title = "Get app state";
    state.readOnly = true;
    state.description =
        "Overview of the running TraceView: version, open project file, workspaces (the "
        "active one is the dashboard on screen), devices with their connection state, and the "
        "screen-size layout being shown. Call this first.";
    state.handler = [window](const QJsonObject&, const AgentToolReply& reply) {
        const WorkspaceManager& workspaces = WorkspaceManager::instance();
        QJsonArray workspaceList;
        for (const Workspace& workspace : workspaces.workspaces()) {
            const bool active = workspace.id == workspaces.activeId();
            const int widgets = active ? window->m_dashboardGrid->items().size()
                                       : workspace.dashboard.value("items").toArray().size();
            workspaceList.append(QJsonObject{{"id", workspace.id},
                                             {"name", workspace.name},
                                             {"icon", workspace.icon},
                                             {"active", active},
                                             {"widgetCount", widgets}});
        }
        QJsonArray devices;
        for (const Device& device : window->m_devicesGrid->devices()) {
            DeviceConnection* connection = window->m_deviceConnections.value(device.id);
            devices.append(QJsonObject{
                {"id", device.id},
                {"name", device.name},
                {"transport", transportTypeLabel(device.transportType)},
                {"connected", connection && connection->isConnected()},
            });
        }
        const QString path = ProjectStore::instance().currentPath();
        reply(AgentToolResult::json(QJsonObject{
            {"version", QCoreApplication::applicationVersion()},
            {"projectFile", DashboardGallery::isBuiltInExample(path) ? QString() : path},
            {"activeWorkspaceId", workspaces.activeId()},
            {"workspaces", workspaceList},
            {"devices", devices},
            {"layout", breakpointToString(window->m_dashboardGrid->currentBreakpoint())},
            {"editMode", window->m_dashboardGrid->editMode()},
        }));
    };
    registry->registerTool(state);

    AgentTool signals_;
    signals_.name = "list_signals";
    signals_.title = "List signals";
    signals_.readOnly = true;
    signals_.description =
        "The telemetry each device publishes, from its manifest: topics (sourceId, topicId, "
        "name) and their fields (fieldId, name, type, unit, declared range). These ids are "
        "what widget configs bind to. A device that never connected has no topics yet.";
    signals_.inputSchema =
        AgentSchema().string("deviceId", "Only this device (from get_app_state).").toJson();
    signals_.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString only = args.value("deviceId").toString();
        QJsonArray devices;
        for (const Device& device : window->m_devicesGrid->devices()) {
            if (!only.isEmpty() && device.id != only) {
                continue;
            }
            DeviceConnection* connection = window->m_deviceConnections.value(device.id);
            QJsonArray topics;
            if (connection && connection->backend()) {
                for (const CatalogTopicInfo& topic : connection->backend()->catalogTopics()) {
                    QJsonArray fields;
                    for (const CatalogTopicField& field : topic.fields) {
                        QJsonObject entry{{"fieldId", field.fieldId},
                                          {"name", field.name},
                                          {"type", field.type},
                                          {"unit", field.unit}};
                        if (!std::isnan(field.minValue)) {
                            entry["min"] = field.minValue;
                        }
                        if (!std::isnan(field.maxValue)) {
                            entry["max"] = field.maxValue;
                        }
                        fields.append(entry);
                    }
                    topics.append(QJsonObject{{"sourceId", formatHexId(topic.sourceId, 8)},
                                              {"topicId", formatHexId(topic.topicId, 4)},
                                              {"name", topic.name},
                                              {"fields", fields}});
                }
            }
            devices.append(QJsonObject{
                {"deviceId", device.id},
                {"name", device.name},
                {"connected", connection && connection->isConnected()},
                {"selfSourceId", formatHexId(window->deviceSelfSourceId(device), 8)},
                {"topics", topics},
            });
        }
        if (!only.isEmpty() && devices.isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("Unknown device \"%1\".").arg(only)));
            return;
        }
        reply(AgentToolResult::json(QJsonObject{{"devices", devices}}));
    };
    registry->registerTool(signals_);

    AgentTool readSignal;
    readSignal.name = "read_signal";
    readSignal.title = "Read signal";
    readSignal.readOnly = true;
    readSignal.description =
        "Recent samples of one telemetry field, with min/max/mean/last over everything kept. "
        "Only fields some widget plots (in any workspace) are recorded: add a chart bound to "
        "the field first if this says it isn't. Times are seconds since the first sample "
        "returned.";
    readSignal.inputSchema =
        AgentSchema()
            .string("deviceId", "Device id (get_app_state).", true)
            .string("sourceId", "Hex text, e.g. \"0x00000001\" (list_signals).", true)
            .string("topicId", "Hex text, e.g. \"0x0101\" (list_signals).", true)
            .integer("fieldId", "Field id (list_signals).", true)
            .integer("maxPoints", "Samples to return, evenly spread (default 200, max 2000).")
            .toJson();
    readSignal.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        TelemetryHistoryKey key;
        key.deviceId = args.value("deviceId").toString();
        key.sourceId = quint32(args.value("sourceId").toString().toULongLong(nullptr, 0));
        key.topicId = quint16(args.value("topicId").toString().toUInt(nullptr, 0));
        key.fieldId = quint16(args.value("fieldId").toInt());
        const TelemetrySeriesBuffer* buffer = window->m_telemetryHistory.buffer(key);
        if (!buffer) {
            reply(AgentToolResult::error(QStringLiteral(
                "That field isn't being recorded: no widget plots it. Add a chart bound to it "
                "(add_widget), wait for data, then read again.")));
            return;
        }
        const QVector<TelemetrySeriesBuffer::Sample>& samples = buffer->samples();
        if (samples.isEmpty()) {
            reply(AgentToolResult::json(QJsonObject{{"count", 0}}));
            return;
        }
        double minimum = samples.first().value;
        double maximum = minimum;
        double sum = 0.0;
        for (const TelemetrySeriesBuffer::Sample& sample : samples) {
            minimum = qMin(minimum, sample.value);
            maximum = qMax(maximum, sample.value);
            sum += sample.value;
        }
        const int wanted = qBound(
            1, args.contains("maxPoints") ? args.value("maxPoints").toInt() : kDefaultSignalPoints,
            kMaxSignalPoints);
        const int count = samples.size();
        const int points = qMin(wanted, count);
        QJsonArray series;
        int first = -1;
        for (int i = 0; i < points; ++i) {
            const int index = points == 1 ? count - 1 : int(qint64(i) * (count - 1) / (points - 1));
            if (first < 0) {
                first = index;
            }
            const double t = double(samples[index].timestampUs - samples[first].timestampUs) / 1e6;
            series.append(QJsonArray{std::round(t * 1000.0) / 1000.0, samples[index].value});
        }
        reply(AgentToolResult::json(QJsonObject{
            {"count", count},
            {"spanSeconds", double(samples.last().timestampUs - samples.first().timestampUs) / 1e6},
            {"min", minimum},
            {"max", maximum},
            {"mean", sum / count},
            {"last", samples.last().value},
            {"samples", series},
        }));
    };
    registry->registerTool(readSignal);

    AgentTool screenshot;
    screenshot.name = "screenshot";
    screenshot.title = "Screenshot";
    screenshot.readOnly = true;
    screenshot.description =
        "A PNG of what TraceView is showing, to check a layout or chart after editing it. "
        "target: \"dashboard\" (default, the whole canvas of the active workspace), "
        "\"window\" (everything, panels included) or a widget id (just that widget).";
    screenshot.inputSchema =
        AgentSchema().string("target", "\"dashboard\", \"window\" or a widget id.").toJson();
    screenshot.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString target = args.value("target").toString("dashboard");
        QPixmap pixmap;
        if (target == QLatin1String("window")) {
            pixmap = window->grab();
        } else if (target == QLatin1String("dashboard")) {
            pixmap = window->m_dashboardGrid->grab();
        } else {
            pixmap = window->m_dashboardGrid->grabItem(target);
            if (pixmap.isNull()) {
                reply(AgentToolResult::error(
                    QStringLiteral("No widget \"%1\" in the active workspace.").arg(target)));
                return;
            }
        }
        reply(AgentToolResult::image(toPng(pixmap)));
    };
    registry->registerTool(screenshot);
}

}  // namespace traceview
