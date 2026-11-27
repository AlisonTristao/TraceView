// MainWindow, layers and properties panels, selection, adding widgets.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "dashboard/widgetconfigeditor.h"
#include "dashboard/widgetregistry.h"
#include "deviceconnection.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "diagnostics/btpmonitortab.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "layerspanel.h"
#include "paneldockcontroller.h"
#include "propertiespanel.h"
#include "ribbon.h"
#include "serialwidgetbridge.h"
#include "theme/dialogpresenter.h"
#include "traceview/version.h"
#include "iconpickerdialog.h"
#include "notificationbell.h"
#include "notificationtoasts.h"

#include "notificationpanel.h"

#include "backend/backend.h"

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::buildLayersPanel() {
    m_layersPanel = new LayersPanel(this);
    connect(m_layersPanel, &LayersPanel::itemSelected, m_dashboardGrid, &DashboardGrid::selectItem);

    // The editing buttons, in the Layers panel above the list: two rows,
    // since five groups do not fit in one.
    auto* toolbar = new QWidget(m_layersPanel);
    auto* toolbarLayout = new QVBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                      kRibbonPageMarginV);
    toolbarLayout->setSpacing(kRibbonGroupPadding);

    auto* toolbarRow1 = new QHBoxLayout();
    toolbarRow1->setSpacing(kRibbonGroupSpacing);
    toolbarRow1->addWidget(Ribbon::createButtonGroup(toolbar, {m_addWidgetAction, m_removeAction}));
    toolbarRow1->addWidget(Ribbon::createButtonGroup(toolbar, {m_copyAction, m_pasteAction}));
    toolbarRow1->addStretch();
    toolbarLayout->addLayout(toolbarRow1);

    auto* toolbarRow2 = new QHBoxLayout();
    toolbarRow2->setSpacing(kRibbonGroupSpacing);
    toolbarRow2->addWidget(Ribbon::createButtonGroup(
        toolbar,
        {m_bringToFrontAction, m_bringForwardAction, m_sendBackwardAction, m_sendToBackAction}));
    toolbarRow2->addWidget(Ribbon::createButtonGroup(toolbar, {m_groupAction, m_ungroupAction}));
    toolbarRow2->addWidget(Ribbon::createButtonGroup(toolbar, {m_undoAction, m_redoAction}));
    toolbarRow2->addStretch();
    toolbarLayout->addLayout(toolbarRow2);

    m_layersPanel->setToolbar(toolbar);

    // A shortcut only fires while a widget its action sits on is visible in
    // the active window. These buttons are the actions' only home, and the
    // panel is hidden outside editing (so Ctrl+Z never worked on the Devices
    // tab) and is a window of its own while floating (so nothing here worked
    // from the dashboard). On the main window they work wherever the panel
    // is; each action's own enabled state still gates it.
    addActions({m_addWidgetAction, m_removeAction, m_copyAction, m_pasteAction,
                m_bringToFrontAction, m_bringForwardAction, m_sendBackwardAction,
                m_sendToBackAction, m_groupAction, m_ungroupAction, m_undoAction, m_redoAction});

    // Only relevant while editing is enabled -- matches m_propertiesPanel
    // (see buildPropertiesPanel() below).
    m_layersPanel->hide();
}

void MainWindow::buildPropertiesPanel() {
    m_propertiesPanel = new PropertiesPanel(this);
    m_propertiesPanel->setAvailableTypes(WidgetRegistry::instance().availableTypes());

    connect(m_propertiesPanel, &PropertiesPanel::typeChangeRequested, this,
            &MainWindow::onPanelTypeChangeRequested);
    connect(m_propertiesPanel, &PropertiesPanel::nameChangeRequested, this,
            &MainWindow::onPanelNameChangeRequested);
    connect(m_propertiesPanel, &PropertiesPanel::keyChangeRequested, this,
            &MainWindow::onPanelKeyChangeRequested);
    connect(m_propertiesPanel, &PropertiesPanel::configChangeRequested, this,
            &MainWindow::onPanelConfigChangeRequested);

    // Only relevant while editing is enabled — matches m_addWidgetAction,
    // which also starts disabled until editingActive() is true (see
    // onRibbonTabChanged/onEditModeToggled).
    m_propertiesPanel->hide();
}

void MainWindow::onTogglePanelsClicked(bool visible) {
    m_panelsVisible = visible;
    updateTogglePanelsIcon();
    updatePanelVisibility();
}

void MainWindow::onSelectionChanged(const QString&) {
    updateSelectionActions();
    refreshPropertiesPanel();
    refreshLayersPanel();
    updatePanelVisibility();
}

void MainWindow::updatePanelVisibility() {
    // Hiding a panel mid-drag would yank it out from under the cursor --
    // m_dockController re-triggers this itself (via dragFinished()) once the
    // gesture ends, so any visibility change that landed during it isn't
    // lost, just deferred.
    if (m_dockController->isDragging()) {
        return;
    }
    // Only the show/hide toggle (m_panelsVisible) opens these panels, never
    // the selection; and only while editingActive().
    const bool showPanels = editingActive() && m_panelsVisible;
    const bool showProperties = showPanels;
    const bool showLayers = showPanels;
    m_propertiesPanel->setVisible(showProperties);
    m_layersPanel->setVisible(showLayers);
    // The toggle shows whether panels are showing now (off while locked).
    // Blocked so it does not loop into onTogglePanelsClicked().
    {
        const QSignalBlocker blocker(m_togglePanelsButton);
        m_togglePanelsButton->setChecked(showPanels);
    }
    // Both panels are floated over m_dashboardGrid rather than laid out
    // beside it (see positionOverlayPanels()), so re-showing one has to
    // explicitly reclaim the top of the stack -- a plain setVisible(true)
    // doesn't change sibling stacking order.
    if (showProperties) {
        m_propertiesPanel->raise();
    }
    if (showLayers) {
        m_layersPanel->raise();
    }
    // The bell's panel is the bell's alone, on every tab; on a phone it is a
    // Page dialog instead (setNotificationPanelOpen()).
    const bool showNotifications = m_notificationPanelOpen && !compactChromeActive();
    m_notificationPanel->setVisible(showNotifications);
    if (showNotifications) {
        m_notificationPanel->raise();
    }
    // Hidden panels give their edge slot up (PanelDockController), so who is
    // where depends on who is showing; positionOverlayPanels() also applies
    // the push margin.
    positionOverlayPanels();
}

void MainWindow::positionOverlayPanels() {
    m_dockController->relayout();
    applyNotificationPush();
}

void MainWindow::updateSelectionActions() {
    const bool hasAnySelection = editingActive() && m_dashboardGrid->selectedCount() > 0;
    const bool hasSingleSelection = editingActive() && !m_dashboardGrid->selectedItemId().isEmpty();
    m_removeAction->setEnabled(hasAnySelection);
    m_copyAction->setEnabled(hasSingleSelection);
    m_pasteAction->setEnabled(editingActive() && m_dashboardGrid->canPaste());
    m_bringToFrontAction->setEnabled(hasSingleSelection);
    m_bringForwardAction->setEnabled(hasSingleSelection);
    m_sendBackwardAction->setEnabled(hasSingleSelection);
    m_sendToBackAction->setEnabled(hasSingleSelection);
    m_groupAction->setEnabled(editingActive() && m_dashboardGrid->selectedCount() >= 2);
    m_ungroupAction->setEnabled(editingActive() && m_dashboardGrid->selectionHasGroup());
}

void MainWindow::refreshPropertiesPanel() {
    const bool hasSelection = !m_dashboardGrid->selectedItemId().isEmpty();
    m_propertiesPanel->setSelection(hasSelection, m_dashboardGrid->selectedItemTypeId(),
                                    m_dashboardGrid->selectedItemDisplayName(),
                                    m_dashboardGrid->selectedItemKey(),
                                    m_dashboardGrid->selectedItemConfig());
}

void MainWindow::refreshLayersPanel() {
    m_layersPanel->setItems(m_dashboardGrid->layerEntries(), m_dashboardGrid->selectedItemId());
}

void MainWindow::onAddWidget() {
    // Drops in the first registered type; DashboardGrid::addItem() selects
    // it immediately, so the properties panel comes up already showing it
    // — the type (and name/key) is picked there, not in a dialog upfront.
    const QVector<WidgetTypeInfo> types = WidgetRegistry::instance().availableTypes();
    if (types.isEmpty()) {
        return;
    }
    m_dashboardGrid->addItem(types.first().typeId);
}

void MainWindow::refreshPropertiesPanelDevices() {
    const QVector<Device> devices = m_devicesGrid->devices();
    QVector<DeviceOption> options;
    options.reserve(devices.size());
    for (const Device& device : devices) {
        // See DeviceOption::selfSourceId -- deviceSelfSourceId() is shared
        // with hubPeersFor() so the two definitions of "this device's own
        // source_id" cannot drift apart.
        DeviceOption option{device.id, device.name, {}, deviceSelfSourceId(device)};
        if (DeviceConnection* connection = m_deviceConnections.value(device.id)) {
            option.catalogTopics = connection->backend()->catalogTopics();
        }
        options.append(option);
    }
    m_propertiesPanel->setAvailableDevices(options);

    // The serial monitors' terminal tabs are labelled by device name, so they
    // need the same list -- follows every add/remove/rename/catalog refresh
    // that lands here.
    QHash<QString, QString> deviceNames;
    for (const DeviceOption& option : options) {
        deviceNames.insert(option.id, option.name);
    }
    if (m_serialWidgetBridge) {
        m_serialWidgetBridge->setDeviceNames(deviceNames);
    }
}

void MainWindow::onPanelTypeChangeRequested(const QString& typeId) {
    m_dashboardGrid->changeSelectedType(typeId);
}

void MainWindow::onPanelNameChangeRequested(const QString& name) {
    m_dashboardGrid->renameSelected(name);
}

void MainWindow::onPanelKeyChangeRequested(const QString& key) {
    if (!m_dashboardGrid->setSelectedKey(key)) {
        postStatus(tr("Key \"%1\" is already used by another widget.").arg(key), 4000,
                   StatusSeverity::Warning);
    }
    // Resyncs the field either way: on success to the committed value (a
    // no-op visually), on rejection to snap the text back to what's
    // actually stored instead of leaving the rejected input showing.
    refreshPropertiesPanel();
}

void MainWindow::onPanelConfigChangeRequested(const QJsonObject& config) {
    m_dashboardGrid->changeSelectedConfig(config);
}

}  // namespace traceview
