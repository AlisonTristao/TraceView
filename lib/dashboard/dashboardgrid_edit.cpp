// DashboardGrid, user edits (copy/paste, rename, z-order, groups) and the apply* functions undo commands call.
// One of the dashboardgrid*.cpp files, split by area; see lib/dashboard/CLAUDE.md.

#include "dashboardgrid.h"

#include <QGuiApplication>
#include <QJsonDocument>
#include <QMimeData>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <limits>
#include "dashboardcell.h"
#include "dashboardcommands.h"
#include "dashboardwidget.h"
#include "widgetregistry.h"

#include <QClipboard>

#include "dashboardgrid_p.h"

namespace traceview {

using namespace dashboardgrid_detail;

void DashboardGrid::removeSelected() {
    removeItems(QStringList(m_selectedItemIds.cbegin(), m_selectedItemIds.cend()));
}

void DashboardGrid::copySelected() const {
    const DashboardItem* item = itemById(selectedItemId());
    if (!item) {
        return;
    }
    const QJsonDocument doc(dashboardItemToJson(*item));
    auto* mimeData = new QMimeData();
    mimeData->setData(kClipboardMimeType, doc.toJson(QJsonDocument::Compact));
    QGuiApplication::clipboard()->setMimeData(mimeData);
}

bool DashboardGrid::canPaste() const {
    const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
    return mimeData && mimeData->hasFormat(kClipboardMimeType);
}

void DashboardGrid::pasteItem() {
    const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
    if (!mimeData || !mimeData->hasFormat(kClipboardMimeType)) {
        return;
    }

    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(mimeData->data(kClipboardMimeType), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return;
    }

    bool ok = false;
    DashboardItem item = dashboardItemFromJson(doc.object(), &ok);
    if (!ok || WidgetRegistry::instance().displayName(item.typeId).isEmpty()) {
        return;
    }

    item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    // Keys must stay unique — the pasted copy starts unkeyed, same as a
    // brand-new item added via addItem(). Group membership doesn't carry
    // over either -- otherwise a pasted copy would silently weld itself
    // into the original's group instead of standing alone.
    item.key.clear();
    item.groupId.clear();

    // The canvas here can be shorter than the one it was copied from: no
    // layout may put it, or let it reach, past its own.
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        const GridSpec& layout = gridSpec(breakpoint);
        DashboardItem::Geometry& geometry = item.geometry(breakpoint);
        geometry.width = qBound(1.0 / layout.columns, geometry.width, 1.0);
        geometry.height =
            qBound(1.0 / layout.rowsPerPage, geometry.height, canvasPages(breakpoint));
        if (!isPlacementValidIn(item, breakpoint) &&
            !findFreeSlot(breakpoint, geometry.width, geometry.height, &geometry.x,
                          &geometry.y)) {
            geometry.x = 0.0;
            geometry.y = 0.0;
        }
    }

    // One cell down-right of the original, else the first free cell. Only
    // the current breakpoint is placed; the others copy the original.
    const GridSpec& spec = gridSpec(m_breakpoint);
    DashboardItem offsetCandidate = item;
    DashboardItem::Geometry& offsetGeometry = offsetCandidate.geometry(m_breakpoint);
    offsetGeometry.x = item.geometry(m_breakpoint).x + 1.0 / spec.columns;
    offsetGeometry.y = item.geometry(m_breakpoint).y + 1.0 / spec.rowsPerPage;
    if (isPlacementFree(offsetCandidate, QString(), m_breakpoint)) {
        item.geometry(m_breakpoint).x = offsetGeometry.x;
        item.geometry(m_breakpoint).y = offsetGeometry.y;
    } else if (double x = 0.0, y = 0.0;
               findFreeSlot(m_breakpoint, item.geometry(m_breakpoint).width,
                            item.geometry(m_breakpoint).height, &x, &y)) {
        item.geometry(m_breakpoint).x = x;
        item.geometry(m_breakpoint).y = y;
    } else {
        item.geometry(m_breakpoint).x = 0.0;
        item.geometry(m_breakpoint).y = 0.0;
    }

    m_undoStack->push(new AddWidgetCommand(this, item));
    selectItem(item.id);
}

void DashboardGrid::removeItem(const QString& itemId) {
    retireCell(itemId);
    if (DashboardCell* cell = m_cells.take(itemId)) {
        cell->deleteLater();
    }
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].id == itemId) {
            m_items.remove(i);
            break;
        }
    }
    scheduleFigureNumbers();
    updateGeometry();
    update();
    emit itemsChanged();
}

void DashboardGrid::changeSelectedType(const QString& newTypeId) {
    changeItemType(selectedItemId(), newTypeId);
}

void DashboardGrid::renameSelected(const QString& newName) {
    renameItem(selectedItemId(), newName);
}

bool DashboardGrid::setSelectedKey(const QString& newKey) {
    return setItemKey(selectedItemId(), newKey);
}

void DashboardGrid::changeSelectedConfig(const QJsonObject& newConfig) {
    setItemConfig(selectedItemId(), newConfig);
}

void DashboardGrid::handleViewConfigChanged(const QString& itemId, const QJsonObject& view) {
    const DashboardItem* item = itemById(itemId);
    if (!item) {
        return;
    }
    QJsonObject config = item->config;
    config[QLatin1String("view")] = view;
    if (item->config == config) {
        return;
    }
    m_undoStack->push(new SetItemConfigCommand(this, itemId, item->config, config));
}

void DashboardGrid::bringSelectedToFront() {
    const QString id = selectedItemId();
    if (id.isEmpty()) {
        return;
    }
    const int from = indexOfItem(id);
    const int to = m_items.size() - 1;
    if (from < 0 || from == to) {
        return;
    }
    m_undoStack->push(new ChangeZOrderCommand(this, id, from, to, tr("Bring to Front")));
}

void DashboardGrid::bringSelectedForward() {
    const QString id = selectedItemId();
    if (id.isEmpty()) {
        return;
    }
    const int from = indexOfItem(id);
    if (from < 0) {
        return;
    }
    const int to = qMin(from + 1, m_items.size() - 1);
    if (from == to) {
        return;
    }
    m_undoStack->push(new ChangeZOrderCommand(this, id, from, to, tr("Bring Forward")));
}

void DashboardGrid::sendSelectedBackward() {
    const QString id = selectedItemId();
    if (id.isEmpty()) {
        return;
    }
    const int from = indexOfItem(id);
    if (from < 0) {
        return;
    }
    const int to = qMax(from - 1, 0);
    if (from == to) {
        return;
    }
    m_undoStack->push(new ChangeZOrderCommand(this, id, from, to, tr("Send Backward")));
}

void DashboardGrid::sendSelectedToBack() {
    const QString id = selectedItemId();
    if (id.isEmpty()) {
        return;
    }
    const int from = indexOfItem(id);
    if (from <= 0) {
        return;
    }
    m_undoStack->push(new ChangeZOrderCommand(this, id, from, 0, tr("Send to Back")));
}

void DashboardGrid::groupSelected() {
    if (m_selectedItemIds.size() < 2) {
        return;
    }
    QMap<QString, QString> previousGroupIds;
    for (const QString& id : m_selectedItemIds) {
        if (const DashboardItem* item = itemById(id)) {
            previousGroupIds.insert(id, item->groupId);
        }
    }
    const QString newGroupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_undoStack->push(new GroupItemsCommand(this, previousGroupIds, newGroupId));
}

void DashboardGrid::ungroupSelected() {
    QMap<QString, QString> previousGroupIds;
    for (const QString& id : m_selectedItemIds) {
        if (const DashboardItem* item = itemById(id)) {
            if (!item->groupId.isEmpty()) {
                previousGroupIds.insert(id, item->groupId);
            }
        }
    }
    if (previousGroupIds.isEmpty()) {
        return;
    }
    m_undoStack->push(new UngroupItemsCommand(this, previousGroupIds));
}

void DashboardGrid::applyInsertItem(const DashboardItem& inserted, int index) {
    DashboardItem item = inserted;
    item.config = resolvedConfig(item.config);
    const bool onTop = index < 0 || index >= m_items.size();
    m_items.insert(onTop ? m_items.size() : index, item);
    createCell(item);
    if (!onTop) {
        restackCells();  // a new cell starts over all the others
    }
    updateGeometry();
    update();
    emit itemsChanged();
}

void DashboardGrid::applyRemoveItemById(const QString& itemId) {
    // A selected item is only removed with the rest of the selection, so
    // clearing it all is right.
    if (m_selectedItemIds.contains(itemId)) {
        selectItem(QString());
    }
    removeItem(itemId);
}

void DashboardGrid::applyMove(const QString& itemId, const QPointF& position,
                              DashboardBreakpoint breakpoint) {
    if (DashboardItem* item = itemById(itemId)) {
        DashboardItem::Geometry& geometry = item->geometry(breakpoint);
        geometry.x = position.x();
        geometry.y = position.y();
    }
    // Only visible right now if this is the layout currently on screen --
    // otherwise there's no cell to reposition (see applyResize()'s own
    // comment).
    if (breakpoint == m_breakpoint) {
        relayoutItem(itemId);
    }
}

void DashboardGrid::applyResize(const QString& itemId, const QRectF& geometry,
                                DashboardBreakpoint breakpoint) {
    if (DashboardItem* item = itemById(itemId)) {
        DashboardItem::Geometry& itemGeometry = item->geometry(breakpoint);
        itemGeometry.x = geometry.x();
        itemGeometry.y = geometry.y();
        itemGeometry.width = geometry.width();
        itemGeometry.height = geometry.height();
    }
    // A resize recorded for a breakpoint other than the one currently shown
    // (an undo/redo reaching back to it after the grid was switched away --
    // see ResizeWidgetCommand's own comment) changes stored geometry only;
    // nothing on screen currently reflects that layout to re-lay out.
    if (breakpoint == m_breakpoint) {
        relayoutItem(itemId);
    }
}

void DashboardGrid::applyTypeChange(const QString& itemId, const QString& typeId) {
    DashboardItem* item = itemById(itemId);
    if (!item) {
        return;
    }
    retireCell(itemId);
    item->typeId = typeId;
    if (DashboardCell* oldCell = m_cells.take(itemId)) {
        oldCell->deleteLater();
    }
    if (DashboardCell* newCell = createCell(*item)) {
        restackCells();  // a new cell starts over all the others
        if (m_selectedItemIds.contains(itemId)) {
            newCell->setSelected(true);
            newCell->raise();
        }
    }
    emit itemsChanged();
}

void DashboardGrid::applyRename(const QString& itemId, const QString& name) {
    DashboardItem* item = itemById(itemId);
    if (!item) {
        return;
    }
    item->name = name;
    if (DashboardCell* cell = m_cells.value(itemId)) {
        cell->setTitle(displayNameFor(*item));
    }
    scheduleFigureNumbers();
}

void DashboardGrid::applySetKey(const QString& itemId, const QString& key) {
    if (DashboardItem* item = itemById(itemId)) {
        item->key = key;
        emit itemsChanged();
    }
}

void DashboardGrid::applySetConfig(const QString& itemId, const QJsonObject& requested) {
    if (DashboardItem* item = itemById(itemId)) {
        const QJsonObject config = resolvedConfig(requested);
        item->config = config;
        if (DashboardCell* cell = m_cells.value(itemId)) {
            if (DashboardWidget* content = cell->content()) {
                content->setConfig(config);
            }
            scheduleFigureNumbers();
            // The edit may have changed which device this widget targets --
            // re-derive the dot from that device's last-known state rather
            // than leaving it showing the previous device's.
            const QString deviceId = config.value("deviceId").toString();
            cell->setConnected(!deviceId.isEmpty() &&
                               m_deviceConnectionStates.value(deviceId, false));
        }
    }
}

void DashboardGrid::applyZOrder(const QString& itemId, int index) {
    const int from = indexOfItem(itemId);
    if (from < 0) {
        return;
    }
    index = qBound(0, index, m_items.size() - 1);
    if (from == index) {
        return;
    }
    m_items.move(from, index);
    restackCells();
}

void DashboardGrid::applySetGroup(const QString& itemId, const QString& groupId) {
    if (DashboardItem* item = itemById(itemId)) {
        item->groupId = groupId;
    }
}

void DashboardGrid::restackCells() {
    for (const DashboardItem& item : m_items) {
        if (DashboardCell* cell = m_cells.value(item.id)) {
            cell->raise();
        }
    }
}

}  // namespace traceview
