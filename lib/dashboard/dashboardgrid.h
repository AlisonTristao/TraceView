#pragma once

#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QPixmap>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QUndoStack>
#include <QVariant>
#include <QVector>
#include <QWidget>
#include <array>
#include <functional>
#include <optional>

#include "dashboardcell.h"
#include "dashboarditem.h"

class QRubberBand;

class QPainter;

namespace traceview {

class DashboardWidget;

class AddWidgetCommand;
class RemoveWidgetCommand;
class RemoveWidgetsCommand;
class MoveWidgetsCommand;
class ResizeWidgetCommand;
class SetCanvasHeightCommand;
class ChangeWidgetTypeCommand;
class RenameWidgetCommand;
class SetItemKeyCommand;
class SetItemConfigCommand;
class ChangeZOrderCommand;
class GroupItemsCommand;
class UngroupItemsCommand;

// One entry in a front-to-back or back-to-front listing of dashboard items
// (see DashboardGrid::layerEntries()) -- just enough to populate a layers/
// checklist UI without exposing the rest of DashboardItem (config, geometry).
struct DashboardLayerEntry {
    QString id;
    QString displayName;
};

// A Bootstrap-like grid of DashboardWidgets: each item's position/size is
// stored as fractions of the canvas width and of one page (viewport) height
// (see DashboardItem::Geometry), so layouts stay resolution-independent — an
// item keeps its relative spot/size across resizes with no clamping or
// reflow needed. A per-breakpoint logical division count (see kGridSpecs in
// the .cpp -- far fewer columns on a phone than a notebook) drives grid-dot
// painting and drag/resize snapping only; it is not part of the persisted
// model. Cells
// are positioned manually (no QLayout) so they can be dragged/resized with
// the mouse in edit mode.
//
// Interaction in edit mode is selection-based: clicking a cell selects it
// (replacing the current selection); Ctrl-click toggles it in/out of a
// multi-selection instead, and dragging a rubber-band rectangle over empty
// canvas selects everything it touches (see toggleItemSelection()/
// selectItems()). Items sharing a non-empty DashboardItem::groupId (see
// groupSelected()/ungroupSelected()) always select and drag together as one
// rigid unit, no matter which member was clicked/dragged. removeSelected()/
// changeSelectedType() and friends act on "the" selected item and are only
// meaningful when exactly one item is selected (see selectedItemId()).
class DashboardGrid : public QWidget {
    Q_OBJECT

    friend class AddWidgetCommand;
    friend class RemoveWidgetCommand;
    friend class RemoveWidgetsCommand;
    friend class MoveWidgetsCommand;
    friend class ResizeWidgetCommand;
    friend class SetCanvasHeightCommand;
    friend class ChangeWidgetTypeCommand;
    friend class RenameWidgetCommand;
    friend class SetItemKeyCommand;
    friend class SetItemConfigCommand;
    friend class ChangeZOrderCommand;
    friend class GroupItemsCommand;
    friend class UngroupItemsCommand;

public:
    explicit DashboardGrid(QWidget* parent = nullptr);

    void setEditMode(bool enabled);
    bool editMode() const {
        return m_editMode;
    }

    // The screen-size layout shown and edited (Large by default). Switching
    // clears the selection and any drag, then re-lays out every cell.
    void setBreakpoint(DashboardBreakpoint breakpoint);
    DashboardBreakpoint currentBreakpoint() const {
        return m_breakpoint;
    }

    // Small/Medium only: grows or shrinks the canvas by one step past the
    // viewport height, adding rows below (items keep their size: y/height
    // are in pages). Shrinking stops at the lowest item; back to the start
    // it is off again. One undo step each. Saved per workspace.
    void growCanvasHeight();
    void shrinkCanvasHeight();
    // 0 = off, else the canvas height in viewport heights. MainWindow sizes
    // DevicePreviewFrame from it.
    double canvasHeightMultiplier(DashboardBreakpoint breakpoint) const {
        return m_canvasHeightMultiplier[size_t(breakpoint)];
    }

    // A device's connection state, for the header dot of every cell bound
    // to it; remembered for cells created or reconfigured later.
    void setDeviceConnected(const QString& deviceId, bool connected);

    // Maps a config's binding onto what its device reports
    // (dashboard/bindingresolver.h). Every config entering the grid goes
    // through it (load, insert, edits, undo/redo). Unset, configs are kept
    // as given.
    using BindingResolver = std::function<QJsonObject(const QJsonObject&)>;
    void setBindingResolver(BindingResolver resolver);
    // Re-runs the resolver after a catalog changed. Not an edit (no undo).
    // Returns whether any config changed.
    bool resolveBindings();

    // Selects just `itemId` (and its group); empty clears.
    void selectItem(const QString& itemId);  // empty string clears selection
    // Ctrl-click entry point: adds/removes itemId (or its whole group, if
    // grouped) to/from the current selection as one unit.
    void toggleItemSelection(const QString& itemId);
    // Rubber-band entry point: replaces (or, if add=true, adds to) the
    // current selection with `ids`, each expanded to its full group.
    void selectItems(const QSet<QString>& ids, bool add);
    // The sole selected item's id, or empty if zero or 2+ items are
    // selected -- every single-item operation below (rename, type/key/config
    // edit, copy, z-order) only acts when this is non-empty.
    QString selectedItemId() const;
    int selectedCount() const {
        return m_selectedItemIds.size();
    }
    QSet<QString> selectedItemIds() const {
        return m_selectedItemIds;
    }
    // True if any selected item belongs to a group -- drives the Ungroup
    // ribbon action's enabled state.
    bool selectionHasGroup() const;
    // Type of the selected item, or empty if nothing is selected.
    QString selectedItemTypeId() const;
    // Effective display name of the selected item (its custom name, or the
    // type's default if none was set), or empty if nothing is selected.
    QString selectedItemDisplayName() const;
    // The selected item's user-defined key (may be empty), or empty if
    // nothing is selected.
    QString selectedItemKey() const;
    // The selected item's type-specific config (see WidgetConfigEditor), or
    // an empty object if nothing is selected.
    QJsonObject selectedItemConfig() const;

    // Auto-places a new item of `typeId` in the first free cell.
    void addItem(const QString& typeId);
    // No-op if nothing is selected; removes every selected item as one undo
    // step when more than one is selected.
    void removeSelected();
    // Puts the selected item on the system clipboard (as a custom MIME
    // type) for a later pasteItem() call. No-op if nothing is selected.
    void copySelected() const;
    // True if the clipboard currently holds something copySelected() put
    // there (possibly from a previous run, or another TraceView window).
    bool canPaste() const;
    // Inserts a new item cloned from whatever copySelected() last put on
    // the clipboard, near the copied item's original spot if that space is
    // free, otherwise in the first free cell. No-op if the clipboard holds
    // nothing pasteable.
    void pasteItem();
    // Swaps the selected item's widget for a new instance of `newTypeId`,
    // keeping its position/size. No-op if nothing is selected, the type is
    // unknown, or unchanged.
    void changeSelectedType(const QString& newTypeId);
    // Sets the selected item's custom display name (pass an empty string to
    // revert to the type's default name). No-op if nothing is selected or
    // the name is unchanged.
    void renameSelected(const QString& newName);
    // Sets the selected item's key (pass an empty string to clear it).
    // Returns false without applying anything if nothing is selected or
    // `newKey` is already used by another item; returns true (including as
    // a no-op) otherwise.
    bool setSelectedKey(const QString& newKey);
    // Sets the selected item's type-specific config. No-op if nothing is
    // selected or the config is unchanged. A `newConfig` without a "view"
    // object keeps the item's current one: the properties panel editors
    // don't know about the view state the header gear menu stores there
    // (see handleViewConfigChanged()), and must not wipe it.
    void changeSelectedConfig(const QJsonObject& newConfig);

    // Reorders the selected item's stacking position among overlapping
    // widgets (see DashboardLayerEntry / layerEntries()). No-op if nothing
    // is selected or it's already at that extreme of the stack.
    void bringSelectedToFront();
    void bringSelectedForward();
    void sendSelectedBackward();
    void sendSelectedToBack();

    // Locks the selected items' positions together as a group: from then on,
    // selecting or dragging any member acts on the whole group at once (see
    // expandGroups()). No-op if fewer than 2 items are selected.
    void groupSelected();
    // Clears the group membership of every selected item that has one.
    void ungroupSelected();

    // Item-addressed edits for callers not driven by the selection -- the AI
    // assistant tools (core/agentapptools.cpp). Each pushes the same undo
    // command as its *Selected() twin above, and leaves the selection alone.
    // Their `error` texts are for the assistant, so they aren't translated.
    const QVector<DashboardItem>& items() const {
        return m_items;
    }
    const DashboardItem* findItem(const QString& itemId) const {
        return itemById(itemId);
    }
    // Adds `item` under a fresh id. A breakpoint whose geometry has no size
    // gets that layout's default footprint in its first free spot (what
    // addItem() does for all three). Returns the new id, or an empty string
    // with `error` set when the type is unknown or the key is taken.
    QString insertItem(DashboardItem item, QString* error = nullptr);
    // False when `itemId` is unknown (or, for the key, already used by
    // another item); true for an accepted value, including an unchanged one.
    bool renameItem(const QString& itemId, const QString& name);
    bool setItemKey(const QString& itemId, const QString& key);
    // Same "view" preservation as changeSelectedConfig().
    bool setItemConfig(const QString& itemId, const QJsonObject& config);
    bool changeItemType(const QString& itemId, const QString& typeId);
    // `geometry` in the same units as DashboardItem::Geometry. False with
    // `error` set when it has no size or leaves that layout's canvas.
    bool setItemGeometry(const QString& itemId, DashboardBreakpoint breakpoint,
                         const QRectF& geometry, QString* error = nullptr);
    // One undo step; unknown ids are skipped. Returns how many were removed.
    int removeItems(const QStringList& itemIds);
    // The item's cell (header and content) as rendered now; null if unknown.
    QPixmap grabItem(const QString& itemId);
    // The base grid of each layout: columns across the canvas width and rows
    // per page (viewport) height, at precision 1. Minimum and default widget
    // sizes are measured in these cells whatever the precision.
    static int gridColumns(DashboardBreakpoint breakpoint);
    static int gridRowsPerPage(DashboardBreakpoint breakpoint);

    // How many snap lines each base cell is split into (1, 2 or 4) for
    // dragging/resizing and the edit-mode dots. Only whole multiples, so every
    // line of a coarser setting is also a line of a finer one. Changing it
    // never moves an item: positions are canvas fractions, and fromJson()
    // lines items up with the finest precision (kMaxGridPrecision), so what
    // was placed on any setting stays put on every other. An item only snaps
    // to the new lines once it is dragged or resized. Saved per workspace
    // (toJson()); a workspace without it loads at 1, the grid it always had.
    static const QVector<int>& gridPrecisionOptions();
    static bool isValidGridPrecision(int precision);
    int gridPrecision() const {
        return m_gridPrecision;
    }
    // False (nothing changed) for a value not in gridPrecisionOptions().
    bool setGridPrecision(int precision);
    // How many viewport heights ("pages") `breakpoint`'s canvas spans: 1.0
    // for Large and for an ungrown Small/Medium, otherwise its
    // canvasHeightMultiplier(). Item y/height are measured in these (see
    // DashboardItem::Geometry).
    double canvasPages(DashboardBreakpoint breakpoint) const;

    QUndoStack* undoStack() const {
        return m_undoStack;
    }

    QJsonObject toJson() const;
    void fromJson(const QJsonObject& object);

    // Key -> content widget, for every item with a non-empty key.
    QMap<QString, DashboardWidget*> keyedWidgets() const;

    // The live config of the item wrapping `widget`, or empty. Looked up,
    // not cached.
    QJsonObject configForWidget(DashboardWidget* widget) const;
    // The id of the item wrapping `widget`, or empty. The widget is rebuilt
    // on every workspace switch; the id stays.
    QString itemIdForWidget(DashboardWidget* widget) const;

    // Every item's id/display name, back-to-front (index 0 is the bottom of
    // the stack) -- the model-order counterpart to keyedWidgets() above, for
    // a UI that needs to list every item regardless of key (see
    // lib/core/layerspanel.h).
    QVector<DashboardLayerEntry> layerEntries() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    // itemId is empty when the selection is cleared; also empty (not the
    // clicked item) while 2+ items are selected -- see selectedItemId().
    void selectionChanged(const QString& itemId);
    // Fires whenever the key->widget association could have changed: item
    // added/removed, a key edited, a type change (swaps the content
    // widget), or a full project load. Move/resize/rename/config edits don't
    // touch this and don't emit it.
    void itemsChanged();
    // Once per widget instance, right after it is built, for whatever must
    // attach to it once (e.g. SerialWidgetBridge).
    void widgetCreated(DashboardWidget* widget);
    // A widget's header clear button was clicked (DashboardCell::
    // chartDataCleared) -- MainWindow drops the retained history of the
    // fields it plots too, or it would come back on the next rebuild.
    void widgetDataCleared(DashboardWidget* widget);

    // Fires whenever the active breakpoint changes -- via setBreakpoint()
    // directly, or a fromJson() load applying whatever breakpoint that
    // project last saved. MainWindow uses this to keep the screen-size
    // button's icon/menu in sync regardless of which of those caused it.
    void breakpointChanged(DashboardBreakpoint breakpoint);
    // The canvas of some layout grew or shrank (undo and redo included); a
    // fromJson() load doesn't emit it.
    void canvasHeightChanged();
    // setGridPrecision() changed it, or a fromJson() load set a different one.
    void gridPrecisionChanged(int precision);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    struct DragOp {
        QString primaryItemId;  // the cell the mouse is actually tracking;
                                // used to compute the drag delta
        QPoint startGlobalPos;
        // Keyed by itemId -- more than one entry only while dragging a
        // multi-selection or group; always exactly one entry while resizing
        // (resize stays single-item, see DashboardCell::setResizable()).
        QMap<QString, DashboardItem> originals;
        QMap<QString, DashboardItem> candidates;
        bool resizing = false;
        DashboardCell::ResizeHandle handle = DashboardCell::ResizeHandle::None;
    };

    // Outer margin (canvas edge <-> widgets) and gutter (widget <-> widget)
    // both resolve to this same pixel value, computed from the canvas's own
    // size — see kGutterFraction in dashboardgrid_p.h for why.
    int gutter() const;
    QRect usableRect() const;
    // The item's full allotted cell, before the half-gutter inset that
    // itemRect() applies to leave visible breathing room around it. Painted
    // as a guide outline in edit mode (see paintEvent()) so the gutter
    // doesn't hide where the cell's actual bounds are while positioning it.
    QRect slotRect(const DashboardItem& item) const;
    QRect itemRect(const DashboardItem& item) const;
    QSize contentSize() const;

    void relayout();
    // The backdrop for the current canvas style (ThemeManager::canvas()).
    // Dots/Grid follow the snap grid (paintSnapGrid()), so the same grid
    // shows whether the padlock is open or not.
    void paintCanvas(QPainter& painter) const;
    // The snap grid at the workspace's precision: dots at each node, or
    // lines when `lines` is set. Thinned where it would crowd, faded at the
    // rim of usableRect().
    void paintSnapGrid(QPainter& painter, bool lines) const;
    void relayoutItem(const QString& itemId);
    // Numbers the widgets printed on the canvas (DashboardWidget::
    // setFigure()) in reading order -- top to bottom, then left to right --
    // on the next event loop pass, so a burst of changes renumbers once.
    void scheduleFigureNumbers();
    void numberFigures();
    void clearItems();
    // Before a cell is deleted: lets its widget finish and keeps its runtime
    // state. Call while the item is still in m_items/m_cells.
    void retireCell(const QString& itemId);
    void removeItem(const QString& itemId);

    // Mutators used by the QUndoCommand subclasses in dashboardcommands.h
    // to apply/unapply one committed change. DashboardGrid stays the only
    // place that actually touches m_items/m_cells; the commands just decide
    // which direction (redo/undo) to call these with.
    // `index` in the back-to-front order; -1 puts it on top.
    void applyInsertItem(const DashboardItem& item, int index = -1);
    void applyRemoveItemById(const QString& itemId);
    // `breakpoint` is the layout the change was made in; cells re-lay out
    // only when it is the current one.
    void applyMove(const QString& itemId, const QPointF& position, DashboardBreakpoint breakpoint);
    // geometry.x()/y()/width()/height() are all fractions (0.0-1.0) of the
    // canvas, matching DashboardItem — a QRectF here since edge/corner
    // resizing can move the anchored position, not just the size.
    void applyResize(const QString& itemId, const QRectF& geometry, DashboardBreakpoint breakpoint);
    void applyCanvasHeight(DashboardBreakpoint breakpoint, double multiplier);
    void applyTypeChange(const QString& itemId, const QString& typeId);
    void applyRename(const QString& itemId, const QString& name);
    void applySetKey(const QString& itemId, const QString& key);
    void applySetConfig(const QString& itemId, const QJsonObject& config);
    // index is clamped to the current item count; a no-op if itemId is
    // unknown or already at that index.
    void applyZOrder(const QString& itemId, int index);
    void applySetGroup(const QString& itemId, const QString& groupId);

    // Applies m_items' order to the cells' stacking: after a z-order change
    // and after a selection raise ends.
    void restackCells();

    // Custom name if set, otherwise the type's registered display name.
    QString displayNameFor(const DashboardItem& item) const;
    // True if no item other than `excludeId` already has `key` (an empty
    // key is always available — it just means "no key set").
    bool isKeyAvailable(const QString& key, const QString& excludeId) const;

    // Snap rows across the whole canvas -- rows per page times canvasPages(),
    // so growing the canvas adds rows below rather than stretching them.
    int totalRows(DashboardBreakpoint breakpoint) const;
    int totalRows() const {
        return totalRows(m_breakpoint);
    }

    bool findFreeSlot(DashboardBreakpoint breakpoint, double width, double height, double* outX,
                      double* outY) const;
    // Canvas-bounds check only -- overlapping another item is allowed. Used
    // to accept/reject an interactive drag or resize.
    bool isPlacementValid(const DashboardItem& candidate, const QString& excludeId) const;
    bool isPlacementValidIn(const DashboardItem& candidate, DashboardBreakpoint breakpoint) const;
    // Valid and overlapping nothing: for placing a new or pasted item.
    bool isPlacementFree(const DashboardItem& candidate, const QString& excludeId,
                         DashboardBreakpoint breakpoint) const;
    DashboardItem* itemById(const QString& itemId);
    const DashboardItem* itemById(const QString& itemId) const;
    int indexOfItem(const QString& itemId) const;

    DashboardCell* createCell(const DashboardItem& item);

    // Adds every member of each group in `ids`: the one place "a group acts
    // as one unit" is enforced.
    QSet<QString> expandGroups(const QSet<QString>& ids) const;
    // Core selection mutator: diffs `target` against m_selectedItemIds,
    // updates each affected cell's selected/resizable state, restacks/raises
    // the selection, and emits selectionChanged() -- every public selection
    // entry point funnels through this.
    void applySelection(const QSet<QString>& target);
    // Resize is single-item-only: disables DashboardCell's resize grip on
    // every selected cell whenever more than one item is selected, re-enables
    // it once the selection drops back to <= 1 (see DashboardCell::setResizable()).
    void updateResizableFlags();

    void handleDragStarted(const QString& itemId, const QPoint& globalPos);
    void handleDragMoved(const QString& itemId, const QPoint& globalPos);
    void handleDragFinished(const QString& itemId, const QPoint& globalPos);
    void handleResizeStarted(const QString& itemId, const QPoint& globalPos,
                             DashboardCell::ResizeHandle handle);
    void handleResizeMoved(const QString& itemId, const QPoint& globalPos);
    void handleResizeFinished(const QString& itemId, const QPoint& globalPos);
    void handleSelectRequested(const QString& itemId, Qt::KeyboardModifiers modifiers);
    // A cell's gear menu changed its widget's view state -- stored under
    // the item's config["view"] through the undo stack, so it is saved with
    // the project and Ctrl+Z reverts it like any other config edit.
    void handleViewConfigChanged(const QString& itemId, const QJsonObject& view);

    bool m_editMode = false;
    bool m_figuresPending = false;  // see scheduleFigureNumbers()
    // Which screen-size layout is currently shown/editable -- see
    // setBreakpoint(). Large by default, matching the geometry every
    // existing/legacy dashboard already has.
    DashboardBreakpoint m_breakpoint = DashboardBreakpoint::Large;
    // Per breakpoint, see growCanvasHeight(); 0.0 = off.
    std::array<double, kDashboardBreakpointCount> m_canvasHeightMultiplier{};
    // See setGridPrecision().
    int m_gridPrecision = 1;
    // Snap lines across the width / per page at the current precision.
    int snapColumns(DashboardBreakpoint breakpoint) const;
    int snapRowsPerPage(DashboardBreakpoint breakpoint) const;
    // deviceId -> last-known connected state, pushed by setDeviceConnected().
    // A device with no entry (never reported) counts as disconnected.
    QHash<QString, bool> m_deviceConnectionStates;
    QSet<QString> m_selectedItemIds;

    QVector<DashboardItem> m_items;
    QMap<QString, DashboardCell*> m_cells;
    // Items of a widget type this build doesn't have (a project from a newer
    // one): not shown, and written back by toJson() exactly as they came,
    // after as many of m_items as they followed in the file.
    struct UnknownItem {
        int knownBefore = 0;
        QJsonObject json;
    };
    QVector<UnknownItem> m_unknownItems;
    // DashboardWidget::runtimeState() per item id, for this session only
    // (never saved). Good only for the same widget type on the same device.
    struct RuntimeState {
        QString typeId;
        QString deviceId;
        QVariant value;
    };
    QHash<QString, RuntimeState> m_runtimeStates;

    std::optional<DragOp> m_drag;

    // Rubber-band selection over empty canvas, created only past
    // startDragDistance() (a shorter press is a click).
    QRubberBand* m_rubberBand = nullptr;
    QPoint m_rubberBandOrigin;
    bool m_rubberBandAdditive = false;
    bool m_rubberBandPending = false;

    // `config` through m_bindingResolver, or unchanged when none is set.
    QJsonObject resolvedConfig(const QJsonObject& config) const;
    BindingResolver m_bindingResolver;

    QUndoStack* m_undoStack;
};

}  // namespace traceview
