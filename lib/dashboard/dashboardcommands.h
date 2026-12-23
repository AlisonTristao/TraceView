#pragma once

#include <QJsonObject>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QUndoCommand>
#include <QVector>

#include "dashboarditem.h"

namespace traceview {

class DashboardGrid;

// One QUndoCommand per DashboardGrid mutation, replacing whole-dashboard
// JSON snapshots. Each command only stores the small bit of state its
// operation touches and forwards to a DashboardGrid::apply*() helper — the
// grid remains the single place that knows how to mutate its item/cell
// state; these classes are just undo/redo bookkeeping around that.

class AddWidgetCommand : public QUndoCommand {
public:
    AddWidgetCommand(DashboardGrid* grid, const DashboardItem& item);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    DashboardItem m_item;
};

class RemoveWidgetCommand : public QUndoCommand {
public:
    // `index`: the item's position in the back-to-front order, where undo
    // puts it back.
    RemoveWidgetCommand(DashboardGrid* grid, const DashboardItem& item, int index);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    DashboardItem m_item;
    int m_index;
};

// Removes a multi-selection as one undo step. Not a macro of
// RemoveWidgetCommands: each of those re-selects only its own item on undo.
class RemoveWidgetsCommand : public QUndoCommand {
public:
    // `indexes`: each item's position in the back-to-front order before the
    // removal, ascending.
    RemoveWidgetsCommand(DashboardGrid* grid, const QVector<DashboardItem>& items,
                         const QVector<int>& indexes);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QVector<DashboardItem> m_items;
    QVector<int> m_indexes;
};

// Moves one or more items as one undo step.
class MoveWidgetsCommand : public QUndoCommand {
public:
    // The layout the move was made in, so undo/redo write back to it even
    // after the grid switched to another.
    MoveWidgetsCommand(DashboardGrid* grid, const QMap<QString, QPointF>& fromPositions,
                       const QMap<QString, QPointF>& toPositions, DashboardBreakpoint breakpoint);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QMap<QString, QPointF> m_fromPositions;
    QMap<QString, QPointF> m_toPositions;
    DashboardBreakpoint m_breakpoint;
};

class ResizeWidgetCommand : public QUndoCommand {
public:
    // Geometry is position + size (both fractions of the canvas) since
    // resizing from a top/left edge or corner moves the anchored position
    // along with the size, not just the size. `breakpoint` pins this to the
    // layout it was recorded in -- same reasoning as MoveWidgetsCommand's.
    ResizeWidgetCommand(DashboardGrid* grid, const QString& itemId, const QRectF& fromGeometry,
                        const QRectF& toGeometry, DashboardBreakpoint breakpoint);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QString m_itemId;
    QRectF m_fromGeometry;
    QRectF m_toGeometry;
    DashboardBreakpoint m_breakpoint;
};

// Grows or shrinks one layout's canvas. In the undo stack with the moves made
// on it, so undoing one never leaves a widget below a canvas shrunk since.
class SetCanvasHeightCommand : public QUndoCommand {
public:
    // Heights as DashboardGrid::canvasHeightMultiplier() gives them.
    SetCanvasHeightCommand(DashboardGrid* grid, DashboardBreakpoint breakpoint, double fromHeight,
                           double toHeight);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    DashboardBreakpoint m_breakpoint;
    double m_fromHeight;
    double m_toHeight;
};

class RenameWidgetCommand : public QUndoCommand {
public:
    RenameWidgetCommand(DashboardGrid* grid, const QString& itemId, const QString& fromName,
                        const QString& toName);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QString m_itemId;
    QString m_fromName;
    QString m_toName;
};

class SetItemKeyCommand : public QUndoCommand {
public:
    SetItemKeyCommand(DashboardGrid* grid, const QString& itemId, const QString& fromKey,
                      const QString& toKey);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QString m_itemId;
    QString m_fromKey;
    QString m_toKey;
};

class SetItemConfigCommand : public QUndoCommand {
public:
    SetItemConfigCommand(DashboardGrid* grid, const QString& itemId, const QJsonObject& fromConfig,
                         const QJsonObject& toConfig);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QString m_itemId;
    QJsonObject m_fromConfig;
    QJsonObject m_toConfig;
};

class ChangeWidgetTypeCommand : public QUndoCommand {
public:
    ChangeWidgetTypeCommand(DashboardGrid* grid, const QString& itemId, const QString& fromTypeId,
                            const QString& toTypeId);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QString m_itemId;
    QString m_fromTypeId;
    QString m_toTypeId;
};

class ChangeZOrderCommand : public QUndoCommand {
public:
    // fromIndex/toIndex are positions in DashboardGrid's back-to-front item
    // order (see DashboardGrid::layerEntries()). label becomes the command's
    // text (e.g. "Bring to Front"), shown in the Undo/Redo action.
    ChangeZOrderCommand(DashboardGrid* grid, const QString& itemId, int fromIndex, int toIndex,
                        const QString& label);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QString m_itemId;
    int m_fromIndex;
    int m_toIndex;
};

// Welds the given items' relative positions together (see
// DashboardGrid::groupSelected()). previousGroupIds stores each item's prior
// groupId individually (not just "ungrouped") so undo correctly restores
// items that were re-grouped out of different existing groups.
class GroupItemsCommand : public QUndoCommand {
public:
    GroupItemsCommand(DashboardGrid* grid, const QMap<QString, QString>& previousGroupIds,
                      const QString& newGroupId);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QMap<QString, QString> m_previousGroupIds;
    QString m_newGroupId;
};

// Clears the given items' group membership (see
// DashboardGrid::ungroupSelected()); previousGroupIds restores each on undo.
class UngroupItemsCommand : public QUndoCommand {
public:
    UngroupItemsCommand(DashboardGrid* grid, const QMap<QString, QString>& previousGroupIds);

    void undo() override;
    void redo() override;

private:
    DashboardGrid* m_grid;
    QMap<QString, QString> m_previousGroupIds;
};

}  // namespace traceview
