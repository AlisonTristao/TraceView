// AgentAppTools, MCP workspace tools (create/get/update/switch/delete).
// One of the agentapptools*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "agentapptools.h"

#include "core/agentapptools.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QMessageBox>
#include <cmath>
#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "project/dashboardgallery.h"
#include "project/workspacemanager.h"
#include "theme/dialogpresenter.h"

#include "agentapptools_p.h"

namespace traceview {

using namespace agentapptools_detail;

void AgentAppTools::registerWorkspaceTools(MainWindow* window, ToolRegistry* registry) {
    AgentTool get;
    get.name = "get_workspace";
    get.title = "Get workspace";
    get.readOnly = true;
    get.description =
        "A workspace's widgets with their full config and their layouts in grid cells, plus "
        "the grid itself (columns and rows per page of each layout). Defaults to the active "
        "workspace.";
    get.inputSchema = AgentSchema().string("workspaceId", "Workspace id (get_app_state).").toJson();
    get.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const WorkspaceManager& workspaces = WorkspaceManager::instance();
        const QString id = args.value("workspaceId").toString(workspaces.activeId());
        const QString name = workspaces.nameFor(id);
        if (name.isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("Unknown workspace \"%1\".").arg(id)));
            return;
        }
        const bool active = id == workspaces.activeId();
        QJsonArray widgets;
        if (active) {
            for (const DashboardItem& item : window->m_dashboardGrid->items()) {
                widgets.append(widgetToJson(item));
            }
        } else {
            for (const QJsonValue& value : workspaces.dashboardFor(id).value("items").toArray()) {
                bool ok = false;
                const DashboardItem item = dashboardItemFromJson(value.toObject(), &ok);
                if (ok) {
                    widgets.append(widgetToJson(item));
                }
            }
        }
        const int gridPrecision =
            active ? window->m_dashboardGrid->gridPrecision()
                   : qMax(1, workspaces.dashboardFor(id).value("gridPrecision").toInt(1));
        reply(AgentToolResult::json(QJsonObject{
            {"id", id},
            {"name", name},
            {"active", active},
            {"grid", gridJson(active ? window->m_dashboardGrid : nullptr)},
            {"gridPrecision", gridPrecision},
            {"widgets", widgets},
        }));
    };
    registry->registerTool(get);

    AgentTool create;
    create.name = "create_workspace";
    create.title = "Create workspace";
    create.description =
        "Adds an empty workspace and makes it the active one, so add_widget fills it next. "
        "The name is made unique if taken. Returns its id.";
    create.inputSchema =
        AgentSchema()
            .string("name", "Workspace name.", true)
            .string("icon", "Icon id such as \"lucide:gauge\" (any Lucide icon name).")
            .toJson();
    create.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString name = args.value("name").toString().trimmed();
        if (name.isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("The name can't be blank.")));
            return;
        }
        WorkspaceManager& workspaces = WorkspaceManager::instance();
        const QString id = window->createWorkspace(name);
        if (args.contains("icon")) {
            workspaces.setIconFor(id, args.value("icon").toString());
            window->refreshWorkspaceStrip();
        }
        window->postStatus(QCoreApplication::translate("AgentAppTools",
                                                       "An AI assistant created workspace \"%1\".")
                               .arg(workspaces.nameFor(id)),
                           3000, StatusSeverity::Success);
        reply(AgentToolResult::json(QJsonObject{{"id", id}, {"name", workspaces.nameFor(id)}}));
    };
    registry->registerTool(create);

    AgentTool switchTo;
    switchTo.name = "switch_workspace";
    switchTo.title = "Switch workspace";
    switchTo.description =
        "Makes a workspace the active one (shown on screen); widget tools act on it. Its "
        "dashboard undo history starts over.";
    switchTo.inputSchema =
        AgentSchema().string("workspaceId", "Workspace id (get_app_state).", true).toJson();
    switchTo.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString id = args.value("workspaceId").toString();
        if (WorkspaceManager::instance().nameFor(id).isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("Unknown workspace \"%1\".").arg(id)));
            return;
        }
        window->switchToWorkspace(id);
        reply(AgentToolResult::text(QStringLiteral("Workspace \"%1\" is active.")
                                        .arg(WorkspaceManager::instance().nameFor(id))));
    };
    registry->registerTool(switchTo);

    AgentTool update;
    update.name = "update_workspace";
    update.title = "Update workspace";
    update.description = "Renames a workspace and/or changes its icon.";
    update.inputSchema =
        AgentSchema()
            .string("workspaceId", "Workspace id (get_app_state).", true)
            .string("name", "New name (made unique if taken).")
            .string("icon", "Icon id such as \"lucide:gauge\"; empty for the default.")
            .toJson();
    update.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        WorkspaceManager& workspaces = WorkspaceManager::instance();
        const QString id = args.value("workspaceId").toString();
        if (workspaces.nameFor(id).isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("Unknown workspace \"%1\".").arg(id)));
            return;
        }
        if (args.contains("name") &&
            workspaces.renameWorkspace(id, args.value("name").toString()).isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("The name can't be blank.")));
            return;
        }
        if (args.contains("icon")) {
            workspaces.setIconFor(id, args.value("icon").toString());
        }
        window->refreshWorkspaceStrip();
        reply(AgentToolResult::json(QJsonObject{
            {"id", id}, {"name", workspaces.nameFor(id)}, {"icon", workspaces.iconFor(id)}}));
    };
    registry->registerTool(update);

    AgentTool remove;
    remove.name = "delete_workspace";
    remove.title = "Delete workspace";
    remove.destructive = true;
    remove.description =
        "Deletes a workspace and its widgets after the user confirms in a dialog; this can't "
        "be undone. The last remaining workspace can't be deleted.";
    remove.inputSchema =
        AgentSchema().string("workspaceId", "Workspace id (get_app_state).", true).toJson();
    remove.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        WorkspaceManager& workspaces = WorkspaceManager::instance();
        const QString id = args.value("workspaceId").toString();
        const QString name = workspaces.nameFor(id);
        if (name.isEmpty()) {
            reply(AgentToolResult::error(QStringLiteral("Unknown workspace \"%1\".").arg(id)));
            return;
        }
        if (workspaces.workspaces().size() <= 1) {
            reply(AgentToolResult::error(QStringLiteral("The last workspace can't be deleted.")));
            return;
        }
        if (DialogPresenter::question(
                window, QCoreApplication::translate("AgentAppTools", "Delete Workspace"),
                QCoreApplication::translate(
                    "AgentAppTools",
                    "An AI assistant wants to delete workspace \"%1\". This cannot be undone.")
                    .arg(name),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            reply(AgentToolResult::error(QStringLiteral("The user declined.")));
            return;
        }
        window->deleteWorkspace(id);
        reply(AgentToolResult::text(QStringLiteral("Deleted workspace \"%1\".").arg(name)));
    };
    registry->registerTool(remove);
}

}  // namespace traceview
