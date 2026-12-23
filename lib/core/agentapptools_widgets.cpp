// AgentAppTools, MCP widget tools (list types, add, update, remove).
// One of the agentapptools*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "agentapptools.h"

#include "core/agentapptools.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QUndoStack>
#include <cmath>
#include "agent/toolregistry.h"
#include "backend/backend.h"
#include "core/mainwindow.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/layoutadvisor.h"
#include "dashboard/widgetagenthelp.h"
#include "dashboard/widgetregistry.h"
#include "project/dashboardgallery.h"

#include "devices/devicesgrid.h"

#include "agentapptools_p.h"

namespace traceview {

using namespace agentapptools_detail;

void AgentAppTools::registerWidgetTools(MainWindow* window, ToolRegistry* registry) {
    QStringList typeIds;
    for (const WidgetTypeInfo& info : WidgetRegistry::instance().availableTypes()) {
        typeIds.append(info.typeId);
    }

    AgentTool types;
    types.name = "list_widget_types";
    types.title = "List widget types";
    types.readOnly = true;
    types.description =
        "Every widget type add_widget can place, with what it shows, the exact shape of its "
        "config and its layout hints: min/ideal/max size (pixels, and cells of the current "
        "layout), aspect range, whether it may sit on another widget (canOverlay) or take "
        "one on top inside its freeZones (fractions of its rect), and areas to keep clear. "
        "Gauge hints are for the default ring; other shapes differ, check_layout knows them.";
    types.handler = [window](const QJsonObject&, const AgentToolReply& reply) {
        const DashboardGrid* grid = window->m_dashboardGrid;
        const DashboardBreakpoint breakpoint = grid->currentBreakpoint();
        const QSizeF cell = layoutCellSize(layoutCanvasSize(grid, breakpoint), breakpoint);
        QJsonArray list;
        for (const WidgetTypeInfo& info : WidgetRegistry::instance().availableTypes()) {
            list.append(QJsonObject{
                {"type", info.typeId},
                {"name", info.displayName},
                {"config", widgetAgentHelp(info.typeId)},
                {"layout", widgetLayoutHintsJson(widgetLayoutHints(info.typeId, {}), cell)}});
        }
        reply(AgentToolResult::json(QJsonObject{{"types", list}}));
    };
    registry->registerTool(types);

    AgentTool add;
    add.name = "add_widget";
    add.title = "Add widget";
    add.description =
        "Places a widget on the active workspace's dashboard (one undo step). Get the config "
        "shape from list_widget_types and the binding ids from list_signals. Returns the "
        "widget as get_workspace lists it.";
    add.inputSchema = AgentSchema()
                          .string("type", "Widget type (list_widget_types).", true, typeIds)
                          .string("name", "Title shown on the widget; empty for the type's.")
                          .string("key", "Optional unique handle for the widget.")
                          .object("config", "Type-specific config (list_widget_types).")
                          .object("layout", layoutDescription(), false, layoutSchema())
                          .toJson();
    add.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        DashboardGrid* grid = window->m_dashboardGrid;
        DashboardItem item;
        item.typeId = args.value("type").toString();
        item.name = args.value("name").toString();
        item.key = args.value("key").toString();
        item.config = args.value("config").toObject();
        QString error;
        QUndoStack* stack = grid->undoStack();
        const int indexBefore = stack->index();
        stack->beginMacro(
            QCoreApplication::translate("AgentAppTools", "Add Widget (AI assistant)"));
        const QString id = grid->insertItem(item, &error);
        const bool placed =
            !id.isEmpty() && applyLayout(grid, id, args.value("layout").toObject(), &error);
        stack->endMacro();
        dropMacro(stack, indexBefore, !placed);
        if (!placed) {
            reply(AgentToolResult::error(error));
            return;
        }
        reply(AgentToolResult::json(widgetToJson(*grid->findItem(id))));
    };
    registry->registerTool(add);

    AgentTool update;
    update.name = "update_widget";
    update.title = "Update widget";
    update.description =
        "Changes a widget on the active workspace (one undo step): name, key, type, config "
        "and/or layout. config is merged into the current one key by key unless replaceConfig "
        "is true.";
    update.inputSchema =
        AgentSchema()
            .string("widgetId", "Widget id (get_workspace).", true)
            .string("name", "New title; empty for the type's default.")
            .string("key", "New key; empty to clear it.")
            .string("type", "New widget type; keeps position, size and config.", false, typeIds)
            .object("config", "Config keys to set (list_widget_types).")
            .boolean("replaceConfig", "Replace the whole config instead of merging.")
            .object("layout", layoutDescription(), false, layoutSchema())
            .toJson();
    update.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        DashboardGrid* grid = window->m_dashboardGrid;
        const QString id = args.value("widgetId").toString();
        const DashboardItem* item = grid->findItem(id);
        if (!item) {
            reply(AgentToolResult::error(
                QStringLiteral("No widget \"%1\" in the active workspace.").arg(id)));
            return;
        }
        QJsonObject config = args.value("config").toObject();
        if (!args.value("replaceConfig").toBool()) {
            QJsonObject merged = item->config;
            for (auto it = config.constBegin(); it != config.constEnd(); ++it) {
                merged[it.key()] = it.value();
            }
            config = merged;
        }

        QString error;
        QUndoStack* stack = grid->undoStack();
        const int indexBefore = stack->index();
        stack->beginMacro(
            QCoreApplication::translate("AgentAppTools", "Edit Widget (AI assistant)"));
        bool ok = true;
        if (args.contains("type")) {
            ok = grid->changeItemType(id, args.value("type").toString());
        }
        if (ok && args.contains("config")) {
            ok = grid->setItemConfig(id, config);
        }
        if (ok && args.contains("name")) {
            ok = grid->renameItem(id, args.value("name").toString());
        }
        if (ok && args.contains("key")) {
            ok = grid->setItemKey(id, args.value("key").toString());
            if (!ok) {
                error = QStringLiteral("Another widget already uses that key.");
            }
        }
        if (ok && args.contains("layout")) {
            ok = applyLayout(grid, id, args.value("layout").toObject(), &error);
        }
        stack->endMacro();
        dropMacro(stack, indexBefore, !ok);
        if (!ok) {
            reply(AgentToolResult::error(error.isEmpty() ? QStringLiteral("Rejected.") : error));
            return;
        }
        reply(AgentToolResult::json(widgetToJson(*grid->findItem(id))));
    };
    registry->registerTool(update);

    AgentTool remove;
    remove.name = "remove_widgets";
    remove.title = "Remove widgets";
    remove.description =
        "Removes widgets from the active workspace as one undo step (undo brings them back).";
    remove.inputSchema = AgentSchema()
                             .array("widgetIds", "Widget ids (get_workspace).",
                                    QJsonObject{{"type", "string"}}, true)
                             .toJson();
    remove.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        QStringList ids;
        for (const QJsonValue& value : args.value("widgetIds").toArray()) {
            ids.append(value.toString());
        }
        const int removed = window->m_dashboardGrid->removeItems(ids);
        if (removed == 0) {
            reply(AgentToolResult::error(
                QStringLiteral("None of those widgets is on the active workspace.")));
            return;
        }
        reply(AgentToolResult::text(QStringLiteral("Removed %1 widget(s).").arg(removed)));
    };
    registry->registerTool(remove);

    const auto historyTool = [window](bool undo) {
        AgentTool tool;
        tool.name = undo ? "undo" : "redo";
        tool.title = undo ? "Undo" : "Redo";
        tool.description =
            undo ? "Undoes the last edits, the user's or yours (each tool call is one step): "
                   "target \"dashboard\" (default) is the active workspace's widgets, "
                   "\"devices\" the device list. Returns what was undone."
                 : "Redoes edits undo took back, on the same targets.";
        tool.inputSchema = AgentSchema()
                               .integer("steps", "How many steps (default 1).")
                               .string("target", "Which history (default dashboard).", false,
                                       {"dashboard", "devices"})
                               .toJson();
        tool.handler = [window, undo](const QJsonObject& args, const AgentToolReply& reply) {
            const bool devices = args.value("target").toString() == QLatin1String("devices");
            QUndoStack* stack = devices ? window->m_devicesGrid->undoStack()
                                        : window->m_dashboardGrid->undoStack();
            const int steps = qMax(1, args.contains("steps") ? args.value("steps").toInt() : 1);
            if (devices && devicesHistoryReachesHardware(stack, undo, steps) &&
                !allowHardware(window, QCoreApplication::translate(
                                           "AgentAppTools",
                                           "bring back how a device is reached, or its script"))) {
                reply(AgentToolResult::error(QStringLiteral("The user declined.")));
                return;
            }
            QJsonArray done;
            for (int i = 0; i < steps && (undo ? stack->canUndo() : stack->canRedo()); ++i) {
                done.append(undo ? stack->undoText() : stack->redoText());
                undo ? stack->undo() : stack->redo();
            }
            reply(AgentToolResult::json(QJsonObject{{undo ? "undone" : "redone", done}}));
        };
        return tool;
    };
    registry->registerTool(historyTool(true));
    registry->registerTool(historyTool(false));
}

}  // namespace traceview
