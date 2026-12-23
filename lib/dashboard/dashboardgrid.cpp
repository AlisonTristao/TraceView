// DashboardGrid, construction, bindings, selection, items and their JSON.

#include "dashboardgrid.h"

#include <QJsonArray>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <limits>
#include "dashboardcell.h"
#include "dashboardcommands.h"
#include "dashboardwidget.h"
#include "preferences/appsettings.h"
#include "traceview/thememanager.h"
#include "widgetregistry.h"

#include <QRubberBand>

#include "dashboardgrid_p.h"

namespace traceview {

using namespace dashboardgrid_detail;

DashboardGrid::DashboardGrid(QWidget* parent) : QWidget(parent), m_undoStack(new QUndoStack(this)) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // A density change moves every cell (the gutter scales with it), a
    // canvas change only repaints -- both arrive as themeChanged.
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const ThemePalette&) {
                relayout();
                update();
            });
    // The app-wide chart style may turn charts printed (or back).
    connect(&AppSettings::instance(), &AppSettings::chartStyleChanged, this,
            &DashboardGrid::scheduleFigureNumbers);
}

void DashboardGrid::setEditMode(bool enabled) {
    if (m_editMode == enabled) {
        return;
    }
    m_editMode = enabled;
    if (!enabled) {
        selectItem(QString());
    }
    const QList<DashboardCell*> cells = m_cells.values();
    for (DashboardCell* cell : cells) {
        cell->setEditMode(enabled);
    }
    // Cell rects do not change; repaint the edit-only chrome.
    update();
}

void DashboardGrid::setDeviceConnected(const QString& deviceId, bool connected) {
    if (deviceId.isEmpty()) {
        return;
    }
    if (m_deviceConnectionStates.contains(deviceId) &&
        m_deviceConnectionStates.value(deviceId) == connected) {
        return;
    }
    m_deviceConnectionStates[deviceId] = connected;

    for (auto it = m_cells.constBegin(); it != m_cells.constEnd(); ++it) {
        const DashboardItem* item = itemById(it.key());
        if (item && item->config.value("deviceId").toString() == deviceId) {
            it.value()->setConnected(connected);
        }
    }
}

void DashboardGrid::setBindingResolver(BindingResolver resolver) {
    m_bindingResolver = std::move(resolver);
}

bool DashboardGrid::resolveBindings() {
    bool changed = false;
    for (DashboardItem& item : m_items) {
        const QJsonObject config = resolvedConfig(item.config);
        if (config == item.config) {
            continue;
        }
        item.config = config;
        changed = true;
        if (DashboardCell* cell = m_cells.value(item.id)) {
            if (DashboardWidget* content = cell->content()) {
                content->setConfig(config);
            }
        }
    }
    return changed;
}

QJsonObject DashboardGrid::resolvedConfig(const QJsonObject& config) const {
    return m_bindingResolver ? m_bindingResolver(config) : config;
}

QJsonObject DashboardGrid::configForWidget(DashboardWidget* widget) const {
    const DashboardItem* item = itemById(itemIdForWidget(widget));
    return item ? item->config : QJsonObject();
}

QString DashboardGrid::itemIdForWidget(DashboardWidget* widget) const {
    for (auto it = m_cells.constBegin(); it != m_cells.constEnd(); ++it) {
        if (it.value()->content() == widget) {
            return it.key();
        }
    }
    return QString();
}

QSet<QString> DashboardGrid::expandGroups(const QSet<QString>& ids) const {
    QSet<QString> groupIds;
    for (const QString& id : ids) {
        if (const DashboardItem* item = itemById(id)) {
            if (!item->groupId.isEmpty()) {
                groupIds.insert(item->groupId);
            }
        }
    }
    if (groupIds.isEmpty()) {
        return ids;
    }

    QSet<QString> result = ids;
    for (const DashboardItem& item : m_items) {
        if (!item.groupId.isEmpty() && groupIds.contains(item.groupId)) {
            result.insert(item.id);
        }
    }
    return result;
}

void DashboardGrid::applySelection(const QSet<QString>& target) {
    if (target == m_selectedItemIds) {
        return;
    }
    for (const QString& id : m_selectedItemIds) {
        if (!target.contains(id)) {
            if (DashboardCell* cell = m_cells.value(id)) {
                cell->setSelected(false);
            }
        }
    }
    m_selectedItemIds = target;
    for (const QString& id : m_selectedItemIds) {
        if (DashboardCell* cell = m_cells.value(id)) {
            cell->setSelected(true);
        }
    }
    updateResizableFlags();
    // Undoes any temporary raise the previous selection got below, restoring
    // the persisted layer order, before (maybe) temporarily raising the new
    // selection -- purely visual, m_items' order is untouched either way.
    restackCells();
    for (const DashboardItem& item : m_items) {
        if (m_selectedItemIds.contains(item.id)) {
            if (DashboardCell* cell = m_cells.value(item.id)) {
                cell->raise();
            }
        }
    }
    emit selectionChanged(selectedItemId());
}

void DashboardGrid::updateResizableFlags() {
    // Multi-selected/grouped cells can be dragged as a unit but not resized
    // from that state -- resizing N items at once has no obvious single
    // meaning, so it's simply disabled until the selection is back to one.
    const bool resizable = m_selectedItemIds.size() <= 1;
    for (const QString& id : m_selectedItemIds) {
        if (DashboardCell* cell = m_cells.value(id)) {
            cell->setResizable(resizable);
        }
    }
}

void DashboardGrid::selectItem(const QString& itemId) {
    QSet<QString> target;
    if (!itemId.isEmpty()) {
        target = expandGroups({itemId});
    }
    applySelection(target);
}

void DashboardGrid::toggleItemSelection(const QString& itemId) {
    if (itemId.isEmpty()) {
        return;
    }
    const QSet<QString> unit = expandGroups({itemId});
    QSet<QString> target = m_selectedItemIds;
    if (target.contains(itemId)) {
        target.subtract(unit);
    } else {
        target.unite(unit);
    }
    applySelection(target);
}

void DashboardGrid::selectItems(const QSet<QString>& ids, bool add) {
    const QSet<QString> expanded = expandGroups(ids);
    applySelection(add ? (m_selectedItemIds + expanded) : expanded);
}

QString DashboardGrid::selectedItemId() const {
    return m_selectedItemIds.size() == 1 ? *m_selectedItemIds.constBegin() : QString();
}

bool DashboardGrid::selectionHasGroup() const {
    for (const QString& id : m_selectedItemIds) {
        if (const DashboardItem* item = itemById(id)) {
            if (!item->groupId.isEmpty()) {
                return true;
            }
        }
    }
    return false;
}

QString DashboardGrid::selectedItemTypeId() const {
    if (const DashboardItem* item = itemById(selectedItemId())) {
        return item->typeId;
    }
    return QString();
}

QString DashboardGrid::selectedItemDisplayName() const {
    if (const DashboardItem* item = itemById(selectedItemId())) {
        return displayNameFor(*item);
    }
    return QString();
}

QString DashboardGrid::selectedItemKey() const {
    if (const DashboardItem* item = itemById(selectedItemId())) {
        return item->key;
    }
    return QString();
}

QJsonObject DashboardGrid::selectedItemConfig() const {
    if (const DashboardItem* item = itemById(selectedItemId())) {
        return item->config;
    }
    return QJsonObject();
}

void DashboardGrid::addItem(const QString& typeId) {
    DashboardItem item;
    item.typeId = typeId;
    const QString id = insertItem(item);
    // Selected right away so the properties panel comes up already showing
    // it — type/name/key are picked there now, not in an upfront dialog.
    if (!id.isEmpty()) {
        selectItem(id);
    }
}

QString DashboardGrid::insertItem(DashboardItem item, QString* error) {
    // A throwaway instance tells wantsCellHeader(), so "which kinds are
    // compact" is defined only there.
    DashboardWidget* probe = WidgetRegistry::instance().create(item.typeId, nullptr);
    if (!probe) {
        if (error) {
            *error = QStringLiteral("Unknown widget type \"%1\".").arg(item.typeId);
        }
        return QString();
    }
    const bool headerless = !probe->wantsCellHeader();
    delete probe;
    if (!isKeyAvailable(item.key, QString())) {
        if (error) {
            *error = QStringLiteral("Another widget already uses the key \"%1\".").arg(item.key);
        }
        return QString();
    }

    item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    // Each screen-size layout gets its own default footprint (in that
    // breakpoint's own cells -- a phone's default is full width, a
    // notebook's a quarter) placed in that layout's first free spot, so a
    // widget added while arranging one size doesn't land on top of
    // something in the others.
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        DashboardItem::Geometry& geometry = item.geometry(breakpoint);
        if (geometry.width > 0.0 && geometry.height > 0.0) {
            continue;
        }
        const GridSpec& spec = gridSpec(breakpoint);
        const double width =
            (headerless ? spec.defaultHeaderlessColumns : spec.defaultColumns) /
            double(spec.columns);
        const double height =
            (headerless ? spec.defaultHeaderlessRows : spec.defaultRows) / double(spec.rowsPerPage);
        double x = 0.0;
        double y = 0.0;
        if (!findFreeSlot(breakpoint, width, height, &x, &y)) {
            x = 0.0;
            y = 0.0;
        }
        geometry = {x, y, width, height};
    }

    m_undoStack->push(new AddWidgetCommand(this, item));
    return item.id;
}

bool DashboardGrid::renameItem(const QString& itemId, const QString& name) {
    const DashboardItem* item = itemById(itemId);
    if (!item) {
        return false;
    }
    if (item->name != name) {
        m_undoStack->push(new RenameWidgetCommand(this, itemId, item->name, name));
    }
    return true;
}

bool DashboardGrid::setItemKey(const QString& itemId, const QString& key) {
    const DashboardItem* item = itemById(itemId);
    if (!item) {
        return false;
    }
    if (item->key == key) {
        return true;
    }
    if (!isKeyAvailable(key, itemId)) {
        return false;
    }
    m_undoStack->push(new SetItemKeyCommand(this, itemId, item->key, key));
    return true;
}

bool DashboardGrid::setItemConfig(const QString& itemId, const QJsonObject& newConfig) {
    const DashboardItem* item = itemById(itemId);
    if (!item) {
        return false;
    }
    QJsonObject config = newConfig;
    if (!config.contains(QLatin1String("view")) && item->config.contains(QLatin1String("view"))) {
        config[QLatin1String("view")] = item->config.value(QLatin1String("view"));
    }
    // Compared as stored: an editor that left out a name the resolver fills
    // straight back in has not changed anything.
    if (item->config != resolvedConfig(config)) {
        m_undoStack->push(new SetItemConfigCommand(this, itemId, item->config, config));
    }
    return true;
}

bool DashboardGrid::changeItemType(const QString& itemId, const QString& typeId) {
    const DashboardItem* item = itemById(itemId);
    if (!item || WidgetRegistry::instance().displayName(typeId).isEmpty()) {
        return false;
    }
    if (item->typeId != typeId) {
        m_undoStack->push(new ChangeWidgetTypeCommand(this, itemId, item->typeId, typeId));
    }
    return true;
}

bool DashboardGrid::setItemGeometry(const QString& itemId, DashboardBreakpoint breakpoint,
                                    const QRectF& geometry, QString* error) {
    const DashboardItem* item = itemById(itemId);
    if (!item) {
        if (error) {
            *error = QStringLiteral("Unknown widget \"%1\".").arg(itemId);
        }
        return false;
    }
    DashboardItem candidate = *item;
    candidate.geometry(breakpoint) = {geometry.x(), geometry.y(), geometry.width(),
                                      geometry.height()};
    if (geometry.width() <= 0.0 || geometry.height() <= 0.0 ||
        !isPlacementValidIn(candidate, breakpoint)) {
        if (error) {
            *error = QStringLiteral("The %1 layout has no room for that position and size.")
                         .arg(breakpointToString(breakpoint));
        }
        return false;
    }
    const DashboardItem::Geometry& from = item->geometry(breakpoint);
    const QRectF fromRect(from.x, from.y, from.width, from.height);
    if (fromRect != geometry) {
        m_undoStack->push(new ResizeWidgetCommand(this, itemId, fromRect, geometry, breakpoint));
    }
    return true;
}

int DashboardGrid::removeItems(const QStringList& itemIds) {
    // Collected in model order (not argument order), each with its place in
    // it, so undo puts every item back in its own layer.
    QVector<DashboardItem> items;
    QVector<int> indexes;
    for (int i = 0; i < m_items.size(); ++i) {
        if (itemIds.contains(m_items[i].id)) {
            items.append(m_items[i]);
            indexes.append(i);
        }
    }
    if (items.size() == 1) {
        m_undoStack->push(new RemoveWidgetCommand(this, items.first(), indexes.first()));
    } else if (!items.isEmpty()) {
        m_undoStack->push(new RemoveWidgetsCommand(this, items, indexes));
    }
    return items.size();
}

QPixmap DashboardGrid::grabItem(const QString& itemId) {
    DashboardCell* cell = m_cells.value(itemId);
    return cell ? cell->grab() : QPixmap();
}

QString DashboardGrid::displayNameFor(const DashboardItem& item) const {
    return item.name.isEmpty() ? WidgetRegistry::instance().displayName(item.typeId) : item.name;
}

bool DashboardGrid::isKeyAvailable(const QString& key, const QString& excludeId) const {
    if (key.isEmpty()) {
        return true;
    }
    for (const DashboardItem& item : m_items) {
        if (item.id != excludeId && item.key == key) {
            return false;
        }
    }
    return true;
}

QMap<QString, DashboardWidget*> DashboardGrid::keyedWidgets() const {
    QMap<QString, DashboardWidget*> result;
    for (const DashboardItem& item : m_items) {
        if (item.key.isEmpty()) {
            continue;
        }
        if (DashboardCell* cell = m_cells.value(item.id)) {
            result.insert(item.key, cell->content());
        }
    }
    return result;
}

QVector<DashboardLayerEntry> DashboardGrid::layerEntries() const {
    QVector<DashboardLayerEntry> result;
    result.reserve(m_items.size());
    for (const DashboardItem& item : m_items) {
        result.append({item.id, displayNameFor(item)});
    }
    return result;
}

QJsonObject DashboardGrid::toJson() const {
    QJsonObject object;

    QJsonArray items;
    int unknown = 0;
    const auto appendUnknownUpTo = [&](int knownBefore) {
        while (unknown < m_unknownItems.size() &&
               m_unknownItems[unknown].knownBefore <= knownBefore) {
            items.append(m_unknownItems[unknown++].json);
        }
    };
    for (int i = 0; i < m_items.size(); ++i) {
        appendUnknownUpTo(i);
        items.append(dashboardItemToJson(m_items[i]));
    }
    appendUnknownUpTo(std::numeric_limits<int>::max());
    object["items"] = items;
    // Informational: MainWindow::loadDashboardJson() overrides it on load.
    object["breakpoint"] = breakpointToString(m_breakpoint);
    // Small/Medium only: part of the arrangement, so it is saved.
    QJsonObject canvasHeightMultiplier;
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        if (!isPreviewBreakpoint(breakpoint)) {
            continue;
        }
        canvasHeightMultiplier[breakpointToString(breakpoint)] =
            m_canvasHeightMultiplier[size_t(breakpoint)];
    }
    object["canvasHeightMultiplier"] = canvasHeightMultiplier;
    object["verticalUnit"] = QString::fromLatin1(kVerticalUnitPage);
    object["gridPrecision"] = m_gridPrecision;
    return object;
}

void DashboardGrid::fromJson(const QJsonObject& object) {
    clearItems();

    const QJsonArray items = object.value("items").toArray();
    QSet<QString> fileIds;
    for (const QJsonValue& value : items) {
        fileIds.insert(value.toObject().value("id").toString());
    }
    QSet<QString> loadedIds;
    for (const QJsonValue& value : items) {
        bool ok = false;
        DashboardItem item = dashboardItemFromJson(value.toObject(), &ok);
        if (!item.typeId.isEmpty() &&
            WidgetRegistry::instance().displayName(item.typeId).isEmpty()) {
            m_unknownItems.append({int(m_items.size()), value.toObject()});
            continue;
        }
        if (!ok) {
            continue;
        }
        if (loadedIds.contains(item.id)) {
            // The same id twice (a file merged by hand). Made from the
            // repeated id, not random: every load has to give the same one,
            // since the runtime state and the subscriptions go by it.
            const QString repeated = item.id;
            for (int n = 2; fileIds.contains(item.id) || loadedIds.contains(item.id); ++n) {
                item.id = QUuid::createUuidV5(QUuid(), QStringLiteral("%1#%2").arg(repeated).arg(n))
                              .toString(QUuid::WithoutBraces);
            }
            if (!isKeyAvailable(item.key, QString())) {
                item.key.clear();
            }
        }
        loadedIds.insert(item.id);
        item.config = resolvedConfig(item.config);
        m_items.append(item);
        createCell(item);
    }

    m_breakpoint = breakpointFromString(object.value("breakpoint").toString());
    const int previousPrecision = m_gridPrecision;
    const int savedPrecision = object.value("gridPrecision").toInt(1);
    m_gridPrecision = isValidGridPrecision(savedPrecision) ? savedPrecision : 1;
    m_canvasHeightMultiplier.fill(0.0);
    const QJsonObject canvasHeightMultiplier = object.value("canvasHeightMultiplier").toObject();
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        if (!isPreviewBreakpoint(breakpoint)) {
            continue;
        }
        m_canvasHeightMultiplier[size_t(breakpoint)] =
            qBound(0.0, canvasHeightMultiplier.value(breakpointToString(breakpoint)).toDouble(0.0),
                   kMaxCanvasPages);
    }
    // Files without "verticalUnit" store y/height as fractions of the whole
    // canvas: scale by the page count to get pages.
    if (object.value("verticalUnit").toString() != QLatin1String(kVerticalUnitPage)) {
        for (int i = 0; i < kDashboardBreakpointCount; ++i) {
            const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
            const double pages = canvasPages(breakpoint);
            if (pages <= 1.0) {
                continue;
            }
            for (DashboardItem& item : m_items) {
                item.geometry(breakpoint).y *= pages;
                item.geometry(breakpoint).height *= pages;
            }
        }
    }
    // Snap every item to its grid (at most half a cell), always at the finest
    // precision so an item placed at 4x never jumps.
    for (int i = 0; i < kDashboardBreakpointCount; ++i) {
        const DashboardBreakpoint breakpoint = DashboardBreakpoint(i);
        const GridSpec& spec = gridSpec(breakpoint);
        const int columns = spec.columns * kMaxGridPrecision;
        const int rows = spec.rowsPerPage * kMaxGridPrecision;
        const double pages = canvasPages(breakpoint);
        for (DashboardItem& item : m_items) {
            DashboardItem::Geometry& geometry = item.geometry(breakpoint);
            geometry.width = qBound(1.0 / spec.columns, snapToGrid(geometry.width, columns), 1.0);
            geometry.height =
                qBound(1.0 / spec.rowsPerPage, snapToGrid(geometry.height, rows), pages);
            geometry.x = qBound(0.0, snapToGrid(geometry.x, columns), 1.0 - geometry.width);
            geometry.y = qBound(0.0, snapToGrid(geometry.y, rows), pages - geometry.height);
        }
    }
    updateGeometry();
    relayout();
    emit itemsChanged();
    emit breakpointChanged(m_breakpoint);
    if (m_gridPrecision != previousPrecision) {
        emit gridPrecisionChanged(m_gridPrecision);
    }
}

void DashboardGrid::retireCell(const QString& itemId) {
    DashboardCell* cell = m_cells.value(itemId);
    const DashboardItem* item = itemById(itemId);
    if (!cell || !item || !cell->content()) {
        return;
    }
    cell->content()->aboutToBeRemoved();
    const QVariant state = cell->content()->runtimeState();
    if (state.isValid()) {
        m_runtimeStates.insert(
            itemId, {item->typeId, item->config.value("deviceId").toString(), state});
    }
}

void DashboardGrid::clearItems() {
    const QStringList ids = m_cells.keys();
    for (const QString& id : ids) {
        retireCell(id);
    }
    qDeleteAll(m_cells);
    m_cells.clear();
    m_items.clear();
    m_unknownItems.clear();
    m_drag.reset();
    m_selectedItemIds.clear();
    if (m_rubberBand) {
        m_rubberBand->deleteLater();
        m_rubberBand = nullptr;
    }
    m_rubberBandPending = false;
}

DashboardItem* DashboardGrid::itemById(const QString& itemId) {
    for (DashboardItem& item : m_items) {
        if (item.id == itemId) {
            return &item;
        }
    }
    return nullptr;
}

const DashboardItem* DashboardGrid::itemById(const QString& itemId) const {
    for (const DashboardItem& item : m_items) {
        if (item.id == itemId) {
            return &item;
        }
    }
    return nullptr;
}

int DashboardGrid::indexOfItem(const QString& itemId) const {
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].id == itemId) {
            return i;
        }
    }
    return -1;
}

DashboardCell* DashboardGrid::createCell(const DashboardItem& item) {
    DashboardWidget* content = WidgetRegistry::instance().create(item.typeId, nullptr);
    if (!content) {
        return nullptr;
    }
    content->setConfig(item.config);
    const RuntimeState state = m_runtimeStates.value(item.id);
    if (state.value.isValid() && state.typeId == item.typeId &&
        state.deviceId == item.config.value("deviceId").toString()) {
        content->restoreRuntimeState(state.value);
    }

    auto* cell = new DashboardCell(item.id, item.typeId, displayNameFor(item), content, this);
    cell->setEditMode(m_editMode);
    const QString deviceId = item.config.value("deviceId").toString();
    cell->setConnected(!deviceId.isEmpty() && m_deviceConnectionStates.value(deviceId, false));
    cell->setGeometry(itemRect(item));
    cell->show();

    connect(cell, &DashboardCell::dragStarted, this, &DashboardGrid::handleDragStarted);
    connect(cell, &DashboardCell::dragMoved, this, &DashboardGrid::handleDragMoved);
    connect(cell, &DashboardCell::dragFinished, this, &DashboardGrid::handleDragFinished);
    connect(cell, &DashboardCell::resizeStarted, this, &DashboardGrid::handleResizeStarted);
    connect(cell, &DashboardCell::resizeMoved, this, &DashboardGrid::handleResizeMoved);
    connect(cell, &DashboardCell::resizeFinished, this, &DashboardGrid::handleResizeFinished);
    connect(cell, &DashboardCell::selectRequested, this, &DashboardGrid::handleSelectRequested);
    connect(cell, &DashboardCell::chartDataCleared, this, &DashboardGrid::widgetDataCleared);
    connect(cell, &DashboardCell::viewConfigChanged, this,
            &DashboardGrid::handleViewConfigChanged);

    m_cells.insert(item.id, cell);
    scheduleFigureNumbers();
    emit widgetCreated(content);
    return cell;
}

}  // namespace traceview
