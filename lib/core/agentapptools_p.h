#pragma once

// Constants and helpers shared by the agentapptools*.cpp files only.

#include "agentapptools.h"

#include "core/agentapptools.h"
#include <QBuffer>
#include <QJsonArray>
#include <QPixmap>
#include <QUndoStack>
#include <cmath>
#include "dashboard/dashboardgrid.h"
#include "project/dashboardgallery.h"
#include "project/projectstore.h"

namespace traceview {
namespace agentapptools_detail {

// Screenshots are scaled down to this on their longer side: enough to read a
// layout, without spending the model's context on full-resolution pixels.
constexpr int kMaxScreenshotSide = 1600;
constexpr int kDefaultSignalPoints = 200;
constexpr int kMaxSignalPoints = 2000;

inline double round2(double value) {
    return std::round(value * 100.0) / 100.0;
}

inline QStringList breakpointNames() {
    QStringList names;
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        names.append(breakpointToString(DashboardBreakpoint(i)));
    }
    return names;
}

// Positions go over the wire in grid cells (see get_workspace's `grid`), not
// DashboardItem's canvas fractions: cells are what the grid snaps to and
// what a model can reason about ("8 columns wide").
inline QJsonObject geometryToCells(const DashboardItem::Geometry& geometry,
                            DashboardBreakpoint breakpoint) {
    const int columns = DashboardGrid::gridColumns(breakpoint);
    const int rows = DashboardGrid::gridRowsPerPage(breakpoint);
    return QJsonObject{
        {"col", round2(geometry.x * columns)},
        {"row", round2(geometry.y * rows)},
        {"cols", round2(geometry.width * columns)},
        {"rows", round2(geometry.height * rows)},
    };
}

inline bool cellsToGeometry(const QJsonObject& cells, DashboardBreakpoint breakpoint, QRectF* out,
                     QString* error) {
    for (const char* key : {"col", "row", "cols", "rows"}) {
        if (!cells.value(QLatin1String(key)).isDouble()) {
            *error = QStringLiteral("Layout \"%1\" needs numeric col, row, cols and rows.")
                         .arg(breakpointToString(breakpoint));
            return false;
        }
    }
    const double columns = DashboardGrid::gridColumns(breakpoint);
    const double rows = DashboardGrid::gridRowsPerPage(breakpoint);
    *out = QRectF(cells.value("col").toDouble() / columns, cells.value("row").toDouble() / rows,
                  cells.value("cols").toDouble() / columns, cells.value("rows").toDouble() / rows);
    return true;
}

inline QJsonObject widgetToJson(const DashboardItem& item) {
    QJsonObject layouts;
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        layouts[breakpointToString(breakpoint)] =
            geometryToCells(item.geometry(breakpoint), breakpoint);
    }
    return QJsonObject{
        {"id", item.id},           {"type", item.typeId},   {"name", item.name},
        {"key", item.key},         {"config", item.config}, {"layouts", layouts},
        {"groupId", item.groupId},
    };
}

// The canvas size, in pixels, one page of `breakpoint` is laid out in:
// the grid's own while it shows that layout, else a typical screen for it
// (a laptop window, a tablet, a phone).
inline QSizeF layoutCanvasSize(const DashboardGrid* grid, DashboardBreakpoint breakpoint) {
    if (grid && grid->currentBreakpoint() == breakpoint && grid->width() > 0 &&
        grid->height() > 0) {
        const double pages = qMax(1.0, grid->canvasPages(breakpoint));
        return QSizeF(grid->width(), grid->height() / pages);
    }
    switch (breakpoint) {
        case DashboardBreakpoint::Small:
            return QSizeF(390, 760);
        case DashboardBreakpoint::Medium:
            return QSizeF(820, 1100);
        case DashboardBreakpoint::Large:
            break;
    }
    return QSizeF(1280, 720);
}

inline QSizeF layoutCellSize(const QSizeF& canvas, DashboardBreakpoint breakpoint) {
    return QSizeF(canvas.width() / DashboardGrid::gridColumns(breakpoint),
                  canvas.height() / DashboardGrid::gridRowsPerPage(breakpoint));
}

inline QJsonObject pixelsToCells(const QRectF& rect, const QSizeF& cell) {
    return QJsonObject{
        {"col", round2(rect.x() / cell.width())},
        {"row", round2(rect.y() / cell.height())},
        {"cols", round2(rect.width() / cell.width())},
        {"rows", round2(rect.height() / cell.height())},
    };
}

inline QJsonObject gridJson(const DashboardGrid* grid) {
    QJsonObject layouts;
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        QJsonObject spec{
            {"columns", DashboardGrid::gridColumns(breakpoint)},
            {"rowsPerPage", DashboardGrid::gridRowsPerPage(breakpoint)},
        };
        if (grid) {
            spec["pages"] = grid->canvasPages(breakpoint);
        }
        layouts[breakpointToString(breakpoint)] = spec;
    }
    return layouts;
}

inline QJsonObject layoutSchema() {
    QJsonObject cells{
        {"type", "object"},
        {"properties", QJsonObject{{"col", QJsonObject{{"type", "number"}}},
                                   {"row", QJsonObject{{"type", "number"}}},
                                   {"cols", QJsonObject{{"type", "number"}}},
                                   {"rows", QJsonObject{{"type", "number"}}}}},
        {"required", QJsonArray{"col", "row", "cols", "rows"}},
    };
    QJsonObject properties;
    for (const QString& name : breakpointNames()) {
        properties[name] = cells;
    }
    return QJsonObject{{"properties", properties}, {"additionalProperties", false}};
}

inline QString layoutDescription() {
    return QStringLiteral(
        "Position and size in grid cells per screen-size layout: {\"large\": {col, row, cols, "
        "rows}, \"medium\": ..., \"small\": ...}. Columns span the canvas width; rows count "
        "per page (one viewport height), see get_workspace's grid. A layout left out keeps its "
        "current placement (add_widget: the default size in the first free spot). large is "
        "the desktop window, small a phone.");
}

// Applies every layout named in `layout`; stops at the first bad one.
inline bool applyLayout(DashboardGrid* grid, const QString& itemId, const QJsonObject& layout,
                 QString* error) {
    for (auto it = layout.constBegin(); it != layout.constEnd(); ++it) {
        const DashboardBreakpoint breakpoint = breakpointFromString(it.key());
        QRectF geometry;
        if (!cellsToGeometry(it.value().toObject(), breakpoint, &geometry, error) ||
            !grid->setItemGeometry(itemId, breakpoint, geometry, error)) {
            return false;
        }
    }
    return true;
}

inline QByteArray toPng(QPixmap pixmap) {
    if (qMax(pixmap.width(), pixmap.height()) > kMaxScreenshotSide) {
        pixmap = pixmap.scaled(kMaxScreenshotSide, kMaxScreenshotSide, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation);
    }
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    pixmap.save(&buffer, "PNG");
    return png;
}

// endMacro() keeps a macro even when nothing in it changed anything, and
// undoing a failed one would leave it behind as a redo step. So it's undone,
// then marked obsolete: QUndoStack::redo() deletes an obsolete command
// without running it.
inline void dropMacro(QUndoStack* stack, int indexBefore, bool rollBack) {
    if (stack->index() <= indexBefore) {
        return;
    }
    QUndoCommand* macro = const_cast<QUndoCommand*>(stack->command(stack->index() - 1));
    if (rollBack || macro->childCount() == 0) {
        stack->undo();
        macro->setObsolete(true);
        stack->redo();
    }
}

// Whether undoing (or redoing) the next `steps` of a DevicesGrid history
// gives some device a new script, link or OTA address, i.e. reaches hardware
// just as setting them does. In agentdevicetools.cpp.
bool devicesHistoryReachesHardware(const QUndoStack* stack, bool undo, int steps);

}  // namespace agentapptools_detail
}  // namespace traceview
