// AgentAppTools, MCP view tools: layout, selection, groups, edit mode, canvas, panels.
// One of the agentapptools*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "agentapptools.h"

#include "core/agentapptools.h"
#include <QJsonArray>
#include <QSet>
#include <QTimer>
#include <cmath>
#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "core/ribbon.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/layoutadvisor.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"
#include "project/workspacemanager.h"
#include "theme/dialogpresenter.h"

#include <QToolButton>

#include "agentapptools_p.h"

namespace traceview {

using namespace agentapptools_detail;

void AgentAppTools::registerDashboardViewTools(MainWindow* window, ToolRegistry* registry) {
    AgentTool layout;
    layout.name = "set_layout";
    layout.title = "Set layout";
    layout.description =
        "Shows (and makes editable) one screen-size layout of the dashboard: large (desktop), "
        "medium (tablet) or small (phone). In User mode the layout follows the window size, so "
        "it can switch back on its own.";
    layout.inputSchema =
        AgentSchema().string("layout", "Layout to show.", true, breakpointNames()).toJson();
    layout.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        window->onScreenSizeBreakpointSelected(
            breakpointFromString(args.value("layout").toString()));
        reply(AgentToolResult::text(
            QStringLiteral("Showing the %1 layout.")
                .arg(breakpointToString(window->m_dashboardGrid->currentBreakpoint()))));
    };
    registry->registerTool(layout);

    AgentTool editMode;
    editMode.name = "set_edit_mode";
    editMode.title = "Set edit mode";
    editMode.description =
        "Turns the dashboard's edit mode (the padlock: drag/resize handles, properties panel) "
        "on or off for the user. Only available while TraceView is in Developer mode; the "
        "widget tools work either way.";
    editMode.inputSchema = AgentSchema().boolean("enabled", "On or off.", true).toJson();
    editMode.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        if (!window->developerUiActive()) {
            reply(AgentToolResult::error(QStringLiteral(
                "Edit mode needs Developer mode; the user has to log in (Access menu).")));
            return;
        }
        window->m_editModeButton->setChecked(args.value("enabled").toBool());
        reply(AgentToolResult::text(window->m_editModeEnabled ? QStringLiteral("Edit mode on.")
                                                              : QStringLiteral("Edit mode off.")));
    };
    registry->registerTool(editMode);

    AgentTool check;
    check.name = "check_layout";
    check.title = "Check layout";
    check.readOnly = true;
    check.description =
        "Reviews the active workspace's layout against each widget's layout hints "
        "(list_widget_types): widgets too small or with empty room past their maximum (a "
        "giant button), a wrong aspect, overlaps (only small controls and LEDs may sit on a "
        "widget, inside its free zones), neighbors whose edges almost line up, empty areas "
        "between widgets (the grid already leaves a gutter between touching widgets, so "
        "widgets should touch), widgets past the canvas. Each issue comes with a suggested "
        "layout in cells when there is one, and "
        "the free overlay spots still unused are listed. Run it after placing widgets and fix "
        "until it reports no problems.";
    check.inputSchema =
        AgentSchema()
            .string("layout", "Screen-size layout to check; defaults to the one showing.", false,
                    {"large", "medium", "small"})
            .toJson();
    check.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const DashboardGrid* grid = window->m_dashboardGrid;
        const DashboardBreakpoint breakpoint =
            args.contains("layout") ? breakpointFromString(args.value("layout").toString())
                                    : grid->currentBreakpoint();
        const QSizeF canvas = layoutCanvasSize(grid, breakpoint);
        const QSizeF cell = layoutCellSize(canvas, breakpoint);
        QVector<LayoutReviewItem> items;
        QHash<QString, QString> names;
        for (const DashboardItem& item : grid->items()) {
            const DashboardItem::Geometry& g = item.geometry(breakpoint);
            items.append({item.id, item.name, item.typeId, item.config,
                          QRectF(g.x * canvas.width(), g.y * canvas.height(),
                                 g.width * canvas.width(), g.height * canvas.height())});
            names.insert(item.id, item.name);
        }
        const LayoutReview review =
            reviewLayout(items, canvas,
                         QSize(DashboardGrid::gridColumns(breakpoint),
                               DashboardGrid::gridRowsPerPage(breakpoint)));
        QJsonArray issues;
        int problems = 0;
        for (const LayoutIssue& issue : review.issues) {
            QJsonObject json{{"widgetId", issue.widgetId},
                             {"widget", names.value(issue.widgetId)},
                             {"severity", layoutSeverityString(issue.severity)},
                             {"kind", issue.kind},
                             {"message", issue.message}};
            if (issue.widgetId.isEmpty() && !issue.suggestedRect.isNull()) {
                json["area"] = pixelsToCells(issue.suggestedRect, cell);  // emptyArea
            } else if (!issue.suggestedRect.isNull()) {
                json["suggestedLayout"] = QJsonObject{
                    {breakpointToString(breakpoint), pixelsToCells(issue.suggestedRect, cell)}};
            }
            problems += issue.severity == LayoutIssue::Severity::Problem ? 1 : 0;
            issues.append(json);
        }
        QJsonArray spots;
        for (const OverlaySpot& spot : review.overlaySpots) {
            spots.append(QJsonObject{{"onWidgetId", spot.widgetId},
                                     {"onWidget", names.value(spot.widgetId)},
                                     {"cells", pixelsToCells(spot.rect, cell)}});
        }
        reply(AgentToolResult::json(QJsonObject{
            {"layout", breakpointToString(breakpoint)},
            {"canvasPx", QJsonObject{{"width", qRound(canvas.width())},
                                     {"height", qRound(canvas.height())}}},
            {"problems", problems},
            {"issues", issues},
            {"overlaySpots", spots},
        }));
    };
    registry->registerTool(check);

    AgentTool arrange;
    arrange.name = "arrange_widget";
    arrange.title = "Arrange widget";
    arrange.description =
        "Moves a widget in the stacking order of overlapping widgets (one undo step).";
    arrange.inputSchema =
        AgentSchema()
            .string("widgetId", "Widget id (get_workspace).", true)
            .string("order", "Where to move it.", true, {"front", "back", "forward", "backward"})
            .toJson();
    arrange.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        DashboardGrid* grid = window->m_dashboardGrid;
        const QString id = args.value("widgetId").toString();
        if (!grid->findItem(id)) {
            reply(AgentToolResult::error(
                QStringLiteral("No widget \"%1\" in the active workspace.").arg(id)));
            return;
        }
        grid->selectItem(id);
        const QString order = args.value("order").toString();
        if (order == QLatin1String("front")) {
            grid->bringSelectedToFront();
        } else if (order == QLatin1String("back")) {
            grid->sendSelectedToBack();
        } else if (order == QLatin1String("forward")) {
            grid->bringSelectedForward();
        } else {
            grid->sendSelectedBackward();
        }
        reply(AgentToolResult::text(QStringLiteral("Done.")));
    };
    registry->registerTool(arrange);

    const auto groupTool = [window](bool group) {
        AgentTool tool;
        tool.name = group ? "group_widgets" : "ungroup_widgets";
        tool.title = group ? "Group widgets" : "Ungroup widgets";
        tool.description = group ? "Welds two or more widgets together so they select and move "
                                   "as one unit (one undo step)."
                                 : "Releases widgets from their groups (one undo step).";
        tool.inputSchema = AgentSchema()
                               .array("widgetIds", "Widget ids (get_workspace).",
                                      QJsonObject{{"type", "string"}}, true)
                               .toJson();
        tool.handler = [window, group](const QJsonObject& args, const AgentToolReply& reply) {
            DashboardGrid* grid = window->m_dashboardGrid;
            QSet<QString> ids;
            for (const QJsonValue& value : args.value("widgetIds").toArray()) {
                if (grid->findItem(value.toString())) {
                    ids.insert(value.toString());
                }
            }
            if (ids.size() < (group ? 2 : 1)) {
                reply(AgentToolResult::error(
                    group ? QStringLiteral("Grouping needs at least two widgets of this workspace.")
                          : QStringLiteral("None of those widgets is on the active workspace.")));
                return;
            }
            grid->selectItems(ids, false);
            group ? grid->groupSelected() : grid->ungroupSelected();
            reply(AgentToolResult::text(QStringLiteral("Done.")));
        };
        return tool;
    };
    registry->registerTool(groupTool(true));
    registry->registerTool(groupTool(false));

    AgentTool select;
    select.name = "select_widget";
    select.title = "Select widget";
    select.description =
        "Selects a widget on screen, to point the user at it (the properties panel shows it "
        "in edit mode). An empty widgetId clears the selection.";
    select.inputSchema = AgentSchema()
                             .string("widgetId", "Widget id (get_workspace); empty to clear.", true)
                             .toJson();
    select.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString id = args.value("widgetId").toString();
        if (!id.isEmpty() && !window->m_dashboardGrid->findItem(id)) {
            reply(AgentToolResult::error(
                QStringLiteral("No widget \"%1\" in the active workspace.").arg(id)));
            return;
        }
        window->m_dashboardGrid->selectItem(id);
        reply(AgentToolResult::text(QStringLiteral("Done.")));
    };
    registry->registerTool(select);

    AgentTool canvas;
    canvas.name = "resize_canvas";
    canvas.title = "Resize canvas";
    canvas.description =
        "Grows (positive steps) or shrinks (negative) the height of the small or medium "
        "layout's canvas, adding pages below for more widgets; it can't shrink past the lowest "
        "widget. Acts on the layout being shown (set_layout); the large layout always matches "
        "the window.";
    canvas.inputSchema =
        AgentSchema().integer("steps", "Steps to grow (<0 shrinks).", true).toJson();
    canvas.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        DashboardGrid* grid = window->m_dashboardGrid;
        const DashboardBreakpoint breakpoint = grid->currentBreakpoint();
        if (!isPreviewBreakpoint(breakpoint)) {
            reply(AgentToolResult::error(
                QStringLiteral("The large layout's canvas matches the window; set_layout small or "
                               "medium first.")));
            return;
        }
        // Each step lays the whole dashboard out again; this many already goes
        // from one end of the canvas's range to the other.
        constexpr int kMaxSteps = 100;
        const int steps = qBound(-kMaxSteps, args.value("steps").toInt(), kMaxSteps);
        QUndoStack* stack = grid->undoStack();
        const int indexBefore = stack->index();
        stack->beginMacro(QCoreApplication::translate("DashboardCommands", "Resize Canvas"));
        for (int i = 0; i < qAbs(steps); ++i) {
            steps > 0 ? grid->growCanvasHeight() : grid->shrinkCanvasHeight();
        }
        stack->endMacro();
        dropMacro(stack, indexBefore, false);
        window->updateCanvasHeightButtons();
        reply(AgentToolResult::json(QJsonObject{{"layout", breakpointToString(breakpoint)},
                                                {"pages", grid->canvasPages(breakpoint)}}));
    };
    registry->registerTool(canvas);

    AgentTool precision;
    precision.name = "set_grid_precision";
    precision.title = "Set grid precision";
    precision.description =
        "Sets how finely the active workspace's grid snaps widgets when dragging/resizing: 1 "
        "(standard), 2 or 4 snap lines per grid cell. Saved with the workspace. Never moves a "
        "widget. Widget positions over MCP stay in base cells (get_workspace's grid), so a "
        "finer precision just allows fractional col/row values like 2.5 or 2.25.";
    precision.inputSchema = AgentSchema().integer("precision", "1, 2 or 4.", true).toJson();
    precision.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const int value = args.value("precision").toInt();
        if (!window->m_dashboardGrid->setGridPrecision(value)) {
            reply(AgentToolResult::error(QStringLiteral("Precision must be 1, 2 or 4.")));
            return;
        }
        reply(AgentToolResult::json(
            QJsonObject{{"gridPrecision", window->m_dashboardGrid->gridPrecision()}}));
    };
    registry->registerTool(precision);

    AgentTool show;
    show.name = "show_view";
    show.title = "Show view";
    show.description =
        "Brings a part of TraceView to the front for the user (and for a following window "
        "screenshot): the Home page (open project, recent projects, nearby robots), the "
        "dashboard, the devices page, the subscriptions view, the OTA page, "
        "the BTP traffic monitor, the notification history, the bell's notification panel "
        "or the settings.";
    show.inputSchema = AgentSchema()
                           .string("view", "What to show.", true,
                                   {"home", "dashboard", "devices", "subscriptions", "ota",
                                    "btp_monitor",
                                    "notifications", "notification_panel", "settings"})
                           .toJson();
    show.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString view = args.value("view").toString();
        // User mode has no way to these: File and the Devices tab are hidden.
        // "Allow everything" opens them all the same, except the Devices page,
        // which has no tab to go to there.
        const bool blocked =
            view == QLatin1String("devices")
                ? window->m_devicesTabIndex < 0 || !window->developerUiActive()
                : (view == QLatin1String("ota") || view == QLatin1String("btp_monitor")) &&
                      !window->developerUiActive() && !AppSettings::instance().agentAutoApprove();
        if (blocked) {
            reply(AgentToolResult::error(QStringLiteral(
                "That view needs Developer mode; the user has to log in (Access menu).")));
            return;
        }
        // Answered first: settings and the notification history are dialogs
        // that would hold the reply until the user closes them.
        reply(AgentToolResult::text(QStringLiteral("Showing %1.").arg(view)));
        QTimer::singleShot(0, window, [window, view] {
            if (view == QLatin1String("home")) {
                window->showHomeTab();
            } else if (view == QLatin1String("dashboard")) {
                window->switchToWorkspace(WorkspaceManager::instance().activeId());
                window->m_ribbon->setCurrentIndex(window->m_dashboardTabIndex);
                window->onRibbonTabChanged(window->m_dashboardTabIndex);
            } else if (view == QLatin1String("devices")) {
                window->m_ribbon->setCurrentIndex(window->m_devicesTabIndex);
                window->onRibbonTabChanged(window->m_devicesTabIndex);
            } else if (view == QLatin1String("subscriptions")) {
                window->switchToWorkspace(QString::fromLatin1(kSubscriptionsWorkspaceId));
            } else if (view == QLatin1String("ota")) {
                window->onOpenOtaTab();
            } else if (view == QLatin1String("btp_monitor")) {
                window->onOpenBtpMonitor();
            } else if (view == QLatin1String("notifications")) {
                window->onShowNotificationHistory();
            } else if (view == QLatin1String("notification_panel")) {
                window->setNotificationPanelOpen(true);
            } else {
                window->onOpenSettings();
            }
        });
    };
    registry->registerTool(show);
}

}  // namespace traceview
