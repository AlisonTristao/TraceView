// DashboardGrid, painting, mouse, and the drag/resize handlers.
// One of the dashboardgrid*.cpp files, split by area; see lib/dashboard/CLAUDE.md.

#include "dashboardgrid.h"

#include <QApplication>
#include <QMouseEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QRubberBand>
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

void DashboardGrid::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    // The canvas pattern (View > Canvas) shows in both modes; with Dots or
    // Grid it is the snap grid itself, so opening the padlock doesn't swap
    // one grid for another.
    if (!m_editMode) {
        paintCanvas(painter);
        return;
    }

    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const CanvasId canvas = ThemeManager::instance().canvas();
    if (canvas == CanvasId::Gradient) {
        paintCanvas(painter);
    }

    // Square outline at each item's full slot (pre-gutter-inset) so the
    // gutter's breathing room doesn't hide where the cell actually snaps to
    // — the cell itself (drawn on top, as a child widget) sits inset from
    // this by half a gutter on every side. Square corners on purpose: this
    // is an alignment guide, not part of the visual design.
    painter.setPen(QPen(palette.border, 1));
    painter.setBrush(Qt::NoBrush);
    for (const DashboardItem& item : m_items) {
        // During a drag every moving item's guide follows its candidate rect.
        const bool isDragCandidate = m_drag && m_drag->candidates.contains(item.id);
        painter.drawRect(slotRect(isDragCandidate ? m_drag->candidates.value(item.id) : item));
    }

    // Edit mode always shows the snap points: as lines when the canvas is
    // Grid, as dots otherwise (Plain/Gradient/Dots).
    paintSnapGrid(painter, canvas == CanvasId::Grid);
}

void DashboardGrid::paintSnapGrid(QPainter& painter, bool lines) const {
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const QRect area = usableRect();
    if (area.width() <= 0 || area.height() <= 0) {
        return;
    }
    // Small gray dots at each grid node (or faint lines) — enough to hint
    // at the snap points without the clutter of a heavy crosshatch over
    // widget content. The outermost couple of rings fade toward zero alpha
    // instead of stopping at full opacity right at usableRect's edge, so
    // the grid dissolves into the margin instead of cutting off mid-dot.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    // At the workspace's precision, but thinned to every 2nd/4th line (still
    // whole base cells, so the dots never drift off the snap lines) wherever
    // they'd crowd closer than kMinGridDotSpacing.
    const int precision = m_gridPrecision;
    const int baseColumns = gridSpec(m_breakpoint).columns;
    const int baseRows = totalRows();
    int columnDivisions = precision;
    while (columnDivisions > 1 &&
           area.width() / double(baseColumns * columnDivisions) < kMinGridDotSpacing) {
        columnDivisions /= 2;
    }
    int rowDivisions = precision;
    while (rowDivisions > 1 &&
           area.height() / double(baseRows * rowDivisions) < kMinGridDotSpacing) {
        rowDivisions /= 2;
    }
    const int columns = baseColumns * columnDivisions;
    const int rows = baseRows * rowDivisions;
    // Fade measured in base cells, so the fading rim keeps the same width
    // whatever the precision.
    const int fadeColumns = kGridEdgeFadeCells * columnDivisions;
    const int fadeRows = kGridEdgeFadeCells * rowDivisions;
    if (lines) {
        QColor line = palette.border;
        line.setAlphaF(line.alphaF() * 0.5f);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setPen(QPen(line, 1));
        for (int c = 0; c <= columns; ++c) {
            const int x = area.left() + qRound(c * area.width() / double(columns));
            painter.drawLine(QPointF(x + 0.5, area.top()), QPointF(x + 0.5, area.bottom()));
        }
        for (int r = 0; r <= rows; ++r) {
            const int y = area.top() + qRound(r * area.height() / double(rows));
            painter.drawLine(QPointF(area.left(), y + 0.5), QPointF(area.right(), y + 0.5));
        }
        painter.restore();
        return;
    }
    for (int c = 0; c <= columns; ++c) {
        const int x = area.left() + qRound(c * area.width() / double(columns));
        const double edgeDistanceX = qMin(c, columns - c) / double(fadeColumns);
        for (int r = 0; r <= rows; ++r) {
            const int y = area.top() + qRound(r * area.height() / double(rows));
            const double edgeFraction = qMin(edgeDistanceX, qMin(r, rows - r) / double(fadeRows));
            QColor dotColor = palette.textDisabled;
            if (edgeFraction < 1.0) {
                // Same steps as before at precision 1: 1/3, 2/3, then full.
                const double cells = edgeFraction * kGridEdgeFadeCells;
                dotColor.setAlphaF(dotColor.alphaF() * (cells + 1.0) /
                                   double(kGridEdgeFadeCells + 1));
            }
            painter.setBrush(dotColor);
            painter.drawEllipse(QPointF(x, y), kGridDotRadius, kGridDotRadius);
        }
    }
    painter.restore();
}

void DashboardGrid::mousePressEvent(QMouseEvent* event) {
    // Reaches us only for clicks that missed every cell (Qt delivers to the
    // topmost child widget directly otherwise) — i.e. empty grid space.
    // Deferred: we don't yet know if this is a plain click (clears the
    // selection, same as always) or the start of a rubber-band drag -- that
    // decision happens in mouseMoveEvent()/mouseReleaseEvent() once we know
    // whether the press actually moved.
    if (m_editMode && event->button() == Qt::LeftButton) {
        m_rubberBandOrigin = event->position().toPoint();
        m_rubberBandAdditive = event->modifiers().testFlag(Qt::ControlModifier);
        m_rubberBandPending = true;
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void DashboardGrid::mouseMoveEvent(QMouseEvent* event) {
    if (m_rubberBandPending) {
        const QPoint pos = event->position().toPoint();
        if (!m_rubberBand &&
            (pos - m_rubberBandOrigin).manhattanLength() >= QApplication::startDragDistance()) {
            m_rubberBand = new QRubberBand(QRubberBand::Rectangle, this);
        }
        if (m_rubberBand) {
            m_rubberBand->setGeometry(QRect(m_rubberBandOrigin, pos).normalized());
            m_rubberBand->show();
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void DashboardGrid::mouseReleaseEvent(QMouseEvent* event) {
    if (m_rubberBandPending) {
        m_rubberBandPending = false;
        if (m_rubberBand) {
            const QRect bandRect = m_rubberBand->geometry();
            m_rubberBand->hide();
            m_rubberBand->deleteLater();
            m_rubberBand = nullptr;

            QSet<QString> hits;
            for (const DashboardItem& item : m_items) {
                if (itemRect(item).intersects(bandRect)) {
                    hits.insert(item.id);
                }
            }
            selectItems(hits, m_rubberBandAdditive);
        } else {
            // A plain click on empty space: clear the selection.
            selectItem(QString());
        }
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void DashboardGrid::paintCanvas(QPainter& painter) const {
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    switch (ThemeManager::instance().canvas()) {
        case CanvasId::Plain:
            return;
        case CanvasId::Gradient: {
            // A soft vertical wash from a hint of the card surface down to
            // the plain background.
            QLinearGradient gradient(0, 0, 0, height());
            QColor top = palette.surface;
            top.setAlphaF(0.55f);
            gradient.setColorAt(0.0, top);
            gradient.setColorAt(1.0, palette.background);
            painter.fillRect(rect(), gradient);
            return;
        }
        case CanvasId::Dots:
            paintSnapGrid(painter, false);
            return;
        case CanvasId::Grid:
            paintSnapGrid(painter, true);
            return;
    }
}

void DashboardGrid::handleDragStarted(const QString& itemId, const QPoint& globalPos) {
    if (!itemById(itemId)) {
        return;
    }
    // Dragging a member of the current multi-selection/group moves every
    // member together; dragging anything else (shouldn't normally happen,
    // since a cell only starts a drag once it's already selected -- see
    // DashboardCell::mousePressEvent) falls back to just that one item.
    const QSet<QString> members =
        m_selectedItemIds.contains(itemId) ? m_selectedItemIds : QSet<QString>{itemId};

    DragOp op;
    op.primaryItemId = itemId;
    op.startGlobalPos = globalPos;
    op.resizing = false;
    for (const QString& id : members) {
        if (const DashboardItem* member = itemById(id)) {
            op.originals.insert(id, *member);
            op.candidates.insert(id, *member);
        }
    }
    m_drag = std::move(op);

    for (auto it = m_drag->originals.constBegin(); it != m_drag->originals.constEnd(); ++it) {
        if (DashboardCell* cell = m_cells.value(it.key())) {
            cell->raise();
            cell->setDragInvalid(false);
        }
    }
}

void DashboardGrid::handleDragMoved(const QString& itemId, const QPoint& globalPos) {
    if (!m_drag || m_drag->primaryItemId != itemId || m_drag->resizing) {
        return;
    }

    const QRect area = usableRect();
    const double pages = canvasPages(m_breakpoint);
    const QPoint deltaPx = globalPos - m_drag->startGlobalPos;
    // Snaps where the dragged item lands, not how far it moved: a delta of
    // whole cells would carry an item that starts between grid lines (a
    // layout from an older, coarser grid) along without ever lining it up.
    // The rest of a multi/group drag follows by the same delta.
    const DashboardItem::Geometry& primary =
        m_drag->originals.value(itemId).geometry(m_breakpoint);
    const int columns = snapColumns(m_breakpoint);
    const int rows = snapRowsPerPage(m_breakpoint);
    double deltaX =
        snapToGrid(primary.x + deltaPx.x() / double(area.width()), columns) - primary.x;
    double deltaY =
        snapToGrid(primary.y + deltaPx.y() / (area.height() / pages), rows) - primary.y;

    // Clamp the delta itself (not each member's candidate independently) so
    // a multi/group drag stays rigid: every member keeps its exact pre-drag
    // offset from the others, even if one of them would hit the canvas edge
    // before the rest do.
    double loDeltaX = -std::numeric_limits<double>::infinity();
    double hiDeltaX = std::numeric_limits<double>::infinity();
    double loDeltaY = -std::numeric_limits<double>::infinity();
    double hiDeltaY = std::numeric_limits<double>::infinity();
    for (auto it = m_drag->originals.constBegin(); it != m_drag->originals.constEnd(); ++it) {
        const DashboardItem::Geometry& original = it.value().geometry(m_breakpoint);
        loDeltaX = qMax(loDeltaX, -original.x);
        hiDeltaX = qMin(hiDeltaX, qMax(0.0, 1.0 - original.width) - original.x);
        loDeltaY = qMax(loDeltaY, -original.y);
        hiDeltaY = qMin(hiDeltaY, qMax(0.0, pages - original.height) - original.y);
    }
    // Defensive only -- shouldn't trigger for a selection that was already
    // entirely on-canvas before the drag started.
    if (loDeltaX <= hiDeltaX) {
        deltaX = qBound(loDeltaX, deltaX, hiDeltaX);
    }
    if (loDeltaY <= hiDeltaY) {
        deltaY = qBound(loDeltaY, deltaY, hiDeltaY);
    }

    for (auto it = m_drag->originals.constBegin(); it != m_drag->originals.constEnd(); ++it) {
        const QString& id = it.key();
        DashboardItem candidate = it.value();
        DashboardItem::Geometry& candidateGeometry = candidate.geometry(m_breakpoint);
        const DashboardItem::Geometry& originalGeometry = it.value().geometry(m_breakpoint);
        candidateGeometry.x = originalGeometry.x + deltaX;
        candidateGeometry.y = originalGeometry.y + deltaY;
        m_drag->candidates[id] = candidate;

        if (DashboardCell* cell = m_cells.value(id)) {
            cell->setGeometry(itemRect(candidate));
            // Live feedback for a candidate that would be rejected on
            // release -- otherwise the cell(s) would silently snap back to
            // their original spot with no warning.
            cell->setDragInvalid(!isPlacementValid(candidate, id));
        }
    }
    update();
}

void DashboardGrid::handleDragFinished(const QString& itemId, const QPoint&) {
    if (!m_drag || m_drag->primaryItemId != itemId) {
        return;
    }

    // All-or-nothing, same as a single-item drag: if any member's candidate
    // would be rejected, commit nothing and let every dragged cell snap back
    // to its unchanged model position below, instead of partially applying
    // the move and desyncing the group.
    bool allValid = true;
    for (auto it = m_drag->candidates.constBegin(); it != m_drag->candidates.constEnd(); ++it) {
        if (!isPlacementValid(it.value(), it.key())) {
            allValid = false;
            break;
        }
    }

    if (allValid) {
        QMap<QString, QPointF> fromPositions;
        QMap<QString, QPointF> toPositions;
        for (auto it = m_drag->originals.constBegin(); it != m_drag->originals.constEnd(); ++it) {
            const QString& id = it.key();
            const DashboardItem::Geometry& original = it.value().geometry(m_breakpoint);
            const DashboardItem::Geometry& candidate =
                m_drag->candidates.value(id).geometry(m_breakpoint);
            if (qAbs(original.x - candidate.x) > kEpsilon ||
                qAbs(original.y - candidate.y) > kEpsilon) {
                fromPositions.insert(id, QPointF(original.x, original.y));
                toPositions.insert(id, QPointF(candidate.x, candidate.y));
            }
        }
        if (!fromPositions.isEmpty()) {
            m_undoStack->push(
                new MoveWidgetsCommand(this, fromPositions, toPositions, m_breakpoint));
        }
    }

    const QStringList draggedIds = m_drag->originals.keys();
    m_drag.reset();
    for (const QString& id : draggedIds) {
        relayoutItem(id);
        if (DashboardCell* cell = m_cells.value(id)) {
            cell->setDragInvalid(false);
        }
    }
}

void DashboardGrid::handleResizeStarted(const QString& itemId, const QPoint& globalPos,
                                        DashboardCell::ResizeHandle handle) {
    const DashboardItem* item = itemById(itemId);
    if (!item) {
        return;
    }
    DragOp op;
    op.primaryItemId = itemId;
    op.startGlobalPos = globalPos;
    op.originals.insert(itemId, *item);
    op.candidates.insert(itemId, *item);
    op.resizing = true;
    op.handle = handle;
    m_drag = std::move(op);

    if (DashboardCell* cell = m_cells.value(itemId)) {
        cell->raise();
        cell->setDragInvalid(false);
    }
}

void DashboardGrid::handleResizeMoved(const QString& itemId, const QPoint& globalPos) {
    if (!m_drag || m_drag->primaryItemId != itemId || !m_drag->resizing) {
        return;
    }

    const QRect area = usableRect();
    const GridSpec& spec = gridSpec(m_breakpoint);
    const double pages = canvasPages(m_breakpoint);
    const QPoint deltaPx = globalPos - m_drag->startGlobalPos;
    const double rawDeltaX = deltaPx.x() / double(area.width());
    const double rawDeltaY = deltaPx.y() / (area.height() / pages);

    // Edges resize a single dimension while anchoring the opposite edge;
    // corners resize both. Left/top anchor the position too, since their
    // opposite (right/bottom) edge is the one that must stay put.
    using Handle = DashboardCell::ResizeHandle;
    const bool resizesRight = m_drag->handle == Handle::Right ||
                              m_drag->handle == Handle::TopRight ||
                              m_drag->handle == Handle::BottomRight;
    const bool resizesLeft = m_drag->handle == Handle::Left || m_drag->handle == Handle::TopLeft ||
                             m_drag->handle == Handle::BottomLeft;
    const bool resizesBottom = m_drag->handle == Handle::Bottom ||
                               m_drag->handle == Handle::BottomLeft ||
                               m_drag->handle == Handle::BottomRight;
    const bool resizesTop = m_drag->handle == Handle::Top || m_drag->handle == Handle::TopLeft ||
                            m_drag->handle == Handle::TopRight;

    DashboardItem candidate = m_drag->originals.value(itemId);
    const DashboardItem::Geometry original = candidate.geometry(m_breakpoint);
    DashboardItem::Geometry& candidateGeometry = candidate.geometry(m_breakpoint);

    const DashboardCell* resizingCell = m_cells.value(itemId);
    const bool compact = resizingCell && !resizingCell->hasHeader();
    const double minWidth =
        (compact ? spec.minHeaderlessColumns : spec.minColumns) / double(spec.columns);
    const double minHeight =
        (compact ? spec.minHeaderlessRows : spec.minRows) / double(spec.rowsPerPage);

    // The moving edge snaps to the nearest grid line (same reasoning as
    // handleDragMoved()); the opposite edge stays exactly where it was.
    // Lines at the workspace's precision; the minimums above stay in base
    // cells so a finer grid doesn't let a chart shrink below its header.
    const int columns = snapColumns(m_breakpoint);
    const int rows = snapRowsPerPage(m_breakpoint);
    if (resizesRight) {
        const double rightEdge = snapToGrid(original.x + original.width + rawDeltaX, columns);
        candidateGeometry.width = qBound(minWidth, rightEdge - original.x,
                                         qMax(minWidth, 1.0 - candidateGeometry.x));
    } else if (resizesLeft) {
        const double rightEdge = original.x + original.width;
        const double leftEdge = snapToGrid(original.x + rawDeltaX, columns);
        candidateGeometry.width =
            qBound(minWidth, rightEdge - leftEdge, qMax(minWidth, rightEdge));
        candidateGeometry.x = rightEdge - candidateGeometry.width;
    }

    if (resizesBottom) {
        const double bottomEdge = snapToGrid(original.y + original.height + rawDeltaY, rows);
        candidateGeometry.height = qBound(minHeight, bottomEdge - original.y,
                                          qMax(minHeight, pages - candidateGeometry.y));
    } else if (resizesTop) {
        const double bottomEdge = original.y + original.height;
        const double topEdge = snapToGrid(original.y + rawDeltaY, rows);
        candidateGeometry.height =
            qBound(minHeight, bottomEdge - topEdge, qMax(minHeight, bottomEdge));
        candidateGeometry.y = bottomEdge - candidateGeometry.height;
    }

    m_drag->candidates[itemId] = candidate;

    if (DashboardCell* resizedCell = m_cells.value(itemId)) {
        resizedCell->setGeometry(itemRect(candidate));
        // Same live rejection feedback as handleDragMoved() above.
        resizedCell->setDragInvalid(!isPlacementValid(candidate, itemId));
    }
    update();
}

void DashboardGrid::handleResizeFinished(const QString& itemId, const QPoint&) {
    if (!m_drag || m_drag->primaryItemId != itemId) {
        return;
    }
    const DashboardItem candidate = m_drag->candidates.value(itemId);
    if (isPlacementValid(candidate, itemId)) {
        if (const DashboardItem* item = itemById(itemId)) {
            const DashboardItem::Geometry& from = item->geometry(m_breakpoint);
            const DashboardItem::Geometry& to = candidate.geometry(m_breakpoint);
            const QRectF fromGeometry(from.x, from.y, from.width, from.height);
            const QRectF toGeometry(to.x, to.y, to.width, to.height);
            const bool changed = qAbs(fromGeometry.x() - toGeometry.x()) > kEpsilon ||
                                 qAbs(fromGeometry.y() - toGeometry.y()) > kEpsilon ||
                                 qAbs(fromGeometry.width() - toGeometry.width()) > kEpsilon ||
                                 qAbs(fromGeometry.height() - toGeometry.height()) > kEpsilon;
            if (changed) {
                m_undoStack->push(
                    new ResizeWidgetCommand(this, itemId, fromGeometry, toGeometry, m_breakpoint));
            }
        }
    }
    m_drag.reset();
    relayoutItem(itemId);
    if (DashboardCell* cell = m_cells.value(itemId)) {
        cell->setDragInvalid(false);
    }
}

void DashboardGrid::handleSelectRequested(const QString& itemId, Qt::KeyboardModifiers modifiers) {
    if (modifiers.testFlag(Qt::ControlModifier)) {
        toggleItemSelection(itemId);
    } else {
        selectItem(itemId);
    }
}

}  // namespace traceview
