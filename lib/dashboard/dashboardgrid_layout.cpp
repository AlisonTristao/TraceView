// DashboardGrid, grid precision, breakpoints, canvas size, geometry and placement.
// One of the dashboardgrid*.cpp files, split by area; see lib/dashboard/CLAUDE.md.

#include "dashboardgrid.h"

#include <QTimer>
#include <algorithm>
#include <cmath>
#include <limits>
#include "dashboardcell.h"
#include "dashboardcommands.h"
#include "dashboardwidget.h"
#include "traceview/thememanager.h"
#include "widgetregistry.h"

#include "dashboardgrid_p.h"

namespace traceview {

using namespace dashboardgrid_detail;

int DashboardGrid::gridColumns(DashboardBreakpoint breakpoint) {
    return gridSpec(breakpoint).columns;
}

int DashboardGrid::gridRowsPerPage(DashboardBreakpoint breakpoint) {
    return gridSpec(breakpoint).rowsPerPage;
}

const QVector<int>& DashboardGrid::gridPrecisionOptions() {
    static const QVector<int> options = {1, 2, kMaxGridPrecision};
    return options;
}

bool DashboardGrid::isValidGridPrecision(int precision) {
    return gridPrecisionOptions().contains(precision);
}

bool DashboardGrid::setGridPrecision(int precision) {
    if (!isValidGridPrecision(precision)) {
        return false;
    }
    if (precision != m_gridPrecision) {
        m_gridPrecision = precision;
        update();
        emit gridPrecisionChanged(m_gridPrecision);
    }
    return true;
}

int DashboardGrid::snapColumns(DashboardBreakpoint breakpoint) const {
    return gridSpec(breakpoint).columns * m_gridPrecision;
}

int DashboardGrid::snapRowsPerPage(DashboardBreakpoint breakpoint) const {
    return gridSpec(breakpoint).rowsPerPage * m_gridPrecision;
}

QSize DashboardGrid::sizeHint() const {
    return contentSize();
}

QSize DashboardGrid::minimumSizeHint() const {
    return contentSize();
}

QSize DashboardGrid::contentSize() const {
    // A floor so the grid never collapses. A grown canvas is sized by
    // DevicePreviewFrame (core/devicepreviewframe.h).
    constexpr QSize kFloor(320, 240);
    return kFloor;
}

void DashboardGrid::growCanvasHeight() {
    if (!isPreviewBreakpoint(m_breakpoint)) {
        return;
    }
    const double multiplier = canvasHeightMultiplier(m_breakpoint);
    // First grow: start one step above 1.0 (matching the width -- already
    // taller than any real phone/tablet's own aspect ratio) rather than
    // from 0, so the very first click gives a visibly taller canvas right
    // away instead of a no-op-looking jump from "off" to "barely on".
    const double grown =
        qMin(kMaxCanvasPages, (multiplier <= 0.0 ? 1.0 : multiplier) + kCanvasHeightStep);
    if (grown > multiplier) {
        m_undoStack->push(new SetCanvasHeightCommand(this, m_breakpoint, multiplier, grown));
    }
}

void DashboardGrid::shrinkCanvasHeight() {
    if (!isPreviewBreakpoint(m_breakpoint)) {
        return;
    }
    const double multiplier = canvasHeightMultiplier(m_breakpoint);
    if (multiplier <= 0.0) {
        return;
    }
    // Never shrink past the lowest item's bottom edge -- that would leave it
    // hanging off the canvas, unreachable and impossible to drag back.
    double contentBottom = 0.0;
    for (const DashboardItem& item : m_items) {
        const DashboardItem::Geometry& geometry = item.geometry(m_breakpoint);
        contentBottom = qMax(contentBottom, geometry.y + geometry.height);
    }
    const double shrunk = qMax(multiplier - kCanvasHeightStep, contentBottom);
    if (shrunk >= multiplier - kEpsilon) {
        return;
    }
    // Shrunk back to the start: fully off, so the scrollbar goes away.
    m_undoStack->push(new SetCanvasHeightCommand(this, m_breakpoint, multiplier,
                                                 shrunk <= 1.0 + kEpsilon ? 0.0 : shrunk));
}

void DashboardGrid::applyCanvasHeight(DashboardBreakpoint breakpoint, double multiplier) {
    m_canvasHeightMultiplier[size_t(breakpoint)] = multiplier;
    if (breakpoint == m_breakpoint) {
        updateGeometry();
        relayout();
    }
    emit canvasHeightChanged();
}

double DashboardGrid::canvasPages(DashboardBreakpoint breakpoint) const {
    if (!isPreviewBreakpoint(breakpoint)) {
        return 1.0;
    }
    return qMax(1.0, m_canvasHeightMultiplier[size_t(breakpoint)]);
}

void DashboardGrid::setBreakpoint(DashboardBreakpoint breakpoint) {
    if (m_breakpoint == breakpoint) {
        return;
    }
    m_breakpoint = breakpoint;
    // Selection and any in-progress drag reference the outgoing breakpoint's
    // geometry (candidates/originals snapshots) -- neither carries over
    // meaningfully to the new one.
    m_drag.reset();
    selectItem(QString());
    relayout();
    // contentSize() differs by breakpoint -- let QScrollArea (see
    // MainWindow) know it needs to re-check whether a scrollbar is needed.
    updateGeometry();
    emit breakpointChanged(m_breakpoint);
}

void DashboardGrid::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    relayout();
}

int DashboardGrid::gutter() const {
    const double scale = ThemeManager::instance().currentDensity().gutterScale;
    return qRound(qBound(kMinGutter, qRound(qMin(width(), height()) * kGutterFraction),
                         kMaxGutter) *
                  scale);
}

QRect DashboardGrid::usableRect() const {
    const int half = gutter() / 2;
    const QRect area = rect().adjusted(half, half, -half, -half);
    return QRect(area.left(), area.top(), qMax(1, area.width()), qMax(1, area.height()));
}

QRect DashboardGrid::slotRect(const DashboardItem& item) const {
    const DashboardItem::Geometry& geometry = item.geometry(m_breakpoint);
    const QRect area = usableRect();
    // y/height are in pages (see DashboardItem::Geometry); the canvas holds
    // canvasPages() of them stacked vertically.
    const double pageHeight = area.height() / canvasPages(m_breakpoint);
    const int left = area.left() + qRound(geometry.x * area.width());
    const int top = area.top() + qRound(geometry.y * pageHeight);
    const int width = qRound(geometry.width * area.width());
    const int height = qRound(geometry.height * pageHeight);
    return QRect(left, top, width, height);
}

QRect DashboardGrid::itemRect(const DashboardItem& item) const {
    const int half = gutter() / 2;
    return slotRect(item).adjusted(half, half, -half, -half);
}

void DashboardGrid::relayout() {
    for (const DashboardItem& item : m_items) {
        if (DashboardCell* cell = m_cells.value(item.id)) {
            cell->setGeometry(itemRect(item));
        }
    }
    scheduleFigureNumbers();
    // The slot-guide outline (see paintEvent()) sits in the gutter just
    // outside each cell's own rect, so moving/resizing a cell doesn't touch
    // any pixel Qt would think to repaint on its own — force it explicitly
    // instead of relying on the child-geometry-change auto-invalidation,
    // which only covers the cell's own (smaller) old/new rect.
    update();
}

void DashboardGrid::relayoutItem(const QString& itemId) {
    if (const DashboardItem* item = itemById(itemId)) {
        if (DashboardCell* cell = m_cells.value(itemId)) {
            cell->setGeometry(itemRect(*item));
        }
    }
    scheduleFigureNumbers();
    update();
}

void DashboardGrid::scheduleFigureNumbers() {
    if (m_figuresPending) {
        return;
    }
    m_figuresPending = true;
    QTimer::singleShot(0, this, &DashboardGrid::numberFigures);
}

void DashboardGrid::numberFigures() {
    m_figuresPending = false;
    QVector<const DashboardItem*> order;
    for (const DashboardItem& item : m_items) {
        order.append(&item);
    }
    std::stable_sort(order.begin(), order.end(),
                     [this](const DashboardItem* a, const DashboardItem* b) {
                         const DashboardItem::Geometry& ga = a->geometry(m_breakpoint);
                         const DashboardItem::Geometry& gb = b->geometry(m_breakpoint);
                         if (qAbs(ga.y - gb.y) > kEpsilon) {
                             return ga.y < gb.y;
                         }
                         return ga.x < gb.x;
                     });
    int figure = 0;
    for (const DashboardItem* item : order) {
        DashboardCell* cell = m_cells.value(item->id);
        if (!cell || !cell->content()) {
            continue;
        }
        DashboardWidget* content = cell->content();
        content->setFigure(content->printedOnCanvas() ? ++figure : 0, displayNameFor(*item));
        cell->syncPrinted();
    }
}

int DashboardGrid::totalRows(DashboardBreakpoint breakpoint) const {
    return qMax(1, qRound(gridSpec(breakpoint).rowsPerPage * canvasPages(breakpoint)));
}

bool DashboardGrid::findFreeSlot(DashboardBreakpoint breakpoint, double width, double height,
                                 double* outX, double* outY) const {
    const GridSpec& spec = gridSpec(breakpoint);
    const int rows = totalRows(breakpoint);
    const int columnCells = qBound(1, qRound(width * spec.columns), spec.columns);
    const int rowCells = qBound(1, qRound(height * spec.rowsPerPage), rows);
    for (int r = 0; r + rowCells <= rows; ++r) {
        for (int c = 0; c + columnCells <= spec.columns; ++c) {
            DashboardItem probe;
            DashboardItem::Geometry& geometry = probe.geometry(breakpoint);
            geometry.x = c / double(spec.columns);
            geometry.y = r / double(spec.rowsPerPage);
            geometry.width = width;
            geometry.height = height;
            if (isPlacementFree(probe, QString(), breakpoint)) {
                *outX = geometry.x;
                *outY = geometry.y;
                return true;
            }
        }
    }
    return false;
}

bool DashboardGrid::isPlacementValid(const DashboardItem& candidate, const QString&) const {
    return isPlacementValidIn(candidate, m_breakpoint);
}

bool DashboardGrid::isPlacementValidIn(const DashboardItem& candidate,
                                       DashboardBreakpoint breakpoint) const {
    const DashboardItem::Geometry& geometry = candidate.geometry(breakpoint);
    if (geometry.x < -kEpsilon || geometry.y < -kEpsilon) {
        return false;
    }
    if (geometry.x + geometry.width > 1.0 + kEpsilon ||
        geometry.y + geometry.height > canvasPages(breakpoint) + kEpsilon) {
        return false;
    }
    return true;
}

bool DashboardGrid::isPlacementFree(const DashboardItem& candidate, const QString& excludeId,
                                    DashboardBreakpoint breakpoint) const {
    if (!isPlacementValidIn(candidate, breakpoint)) {
        return false;
    }

    const DashboardItem::Geometry& geometry = candidate.geometry(breakpoint);
    for (const DashboardItem& other : m_items) {
        if (other.id == excludeId) {
            continue;
        }
        const DashboardItem::Geometry& otherGeometry = other.geometry(breakpoint);
        const bool overlapsX = geometry.x < otherGeometry.x + otherGeometry.width - kEpsilon &&
                               otherGeometry.x < geometry.x + geometry.width - kEpsilon;
        const bool overlapsY = geometry.y < otherGeometry.y + otherGeometry.height - kEpsilon &&
                               otherGeometry.y < geometry.y + geometry.height - kEpsilon;
        if (overlapsX && overlapsY) {
            return false;
        }
    }
    return true;
}

}  // namespace traceview
