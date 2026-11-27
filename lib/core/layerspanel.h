#pragma once

#include <QString>
#include <QVector>

#include "dockablepanel.h"

class QListWidget;
class QListWidgetItem;

namespace traceview {

struct DashboardLayerEntry;

// Every item on the dashboard, front-most first, so a widget hidden behind
// another stays selectable. MainWindow feeds it (setItems()) and turns
// itemSelected() into DashboardGrid::selectItem(), the same path a canvas
// click takes; it never touches DashboardGrid.
class LayersPanel : public DockablePanel {
    Q_OBJECT

public:
    explicit LayersPanel(QWidget* parent = nullptr);

    // entries in DashboardGrid::layerEntries()'s back-to-front order; shown
    // reversed (front-most first). selectedId highlights the matching row
    // (empty clears the highlight). Never emits itemSelected().
    void setItems(const QVector<DashboardLayerEntry>& entries, const QString& selectedId);

    // Hosts the editing toolbar MainWindow builds from its QActions (add,
    // remove, z-order, copy/paste, group, undo/redo) above the list.
    void setToolbar(QWidget* toolbar);

    int preferredThickness() const override;

signals:
    // Empty when the list's current row is cleared (e.g. a click that lands
    // on blank space below the last row).
    void itemSelected(const QString& itemId);

private:
    void onCurrentItemChanged(QListWidgetItem* current);

    // Guards onCurrentItemChanged() while setItems() rebuilds rows, so
    // resyncing the list from DashboardGrid state doesn't loop back into an
    // itemSelected() emission.
    bool m_syncing = false;
    QListWidget* m_list = nullptr;
};

}  // namespace traceview
