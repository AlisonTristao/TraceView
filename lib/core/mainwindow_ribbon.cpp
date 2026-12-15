// MainWindow, the ribbon: tabs, actions, icons, tab switching, edit mode.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QActionGroup>
#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QTimer>
#include <QToolButton>
#include <QUndoGroup>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "appnavbar.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "blediscoveryservice.h"
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "diagnostics/btpmonitortab.h"
#include "diagnostics/notificationlog.h"
#include "diagram/diagramscriptruntime.h"
#include "homepage.h"
#include "nearbyrobots.h"
#include "ota/otadevicepanel.h"
#include "ota/otatab.h"
#include "preferences/appsettings.h"
#include "project/projectstore.h"
#include "project/workspacemanager.h"
#include "ribbon.h"
#include "ribbonicons.h"
#include "touchscroll.h"
#include "theme/dialogpresenter.h"
#include "theme/iconlibrary.h"
#include "traceview/thememanager.h"
#include "traceview/version.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif
#include "iconpickerdialog.h"
#include "paletteeditordialog.h"
#include "workspacestrip.h"
#include "notificationbell.h"

#include "logs/logviewer.h"
#include <QScrollArea>
#include <QStackedWidget>
#include <QTreeWidget>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

Ribbon* MainWindow::buildRibbon() {
    m_addWidgetAction = new QAction(tr("Add"), this);
    m_addWidgetAction->setEnabled(false);
    m_addWidgetAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    connect(m_addWidgetAction, &QAction::triggered, this, &MainWindow::onAddWidget);

    m_removeAction = new QAction(tr("Remove"), this);
    m_removeAction->setEnabled(false);
    m_removeAction->setShortcut(QKeySequence::Delete);
    connect(m_removeAction, &QAction::triggered, m_dashboardGrid, &DashboardGrid::removeSelected);

    m_copyAction = new QAction(tr("Copy"), this);
    m_copyAction->setEnabled(false);
    m_copyAction->setShortcut(QKeySequence::Copy);
    connect(m_copyAction, &QAction::triggered, m_dashboardGrid, &DashboardGrid::copySelected);

    m_pasteAction = new QAction(tr("Paste"), this);
    m_pasteAction->setEnabled(false);
    m_pasteAction->setShortcut(QKeySequence::Paste);
    connect(m_pasteAction, &QAction::triggered, m_dashboardGrid, &DashboardGrid::pasteItem);

    // Z-order shortcuts match the de-facto standard from image editors
    // (Photoshop/Illustrator/Figma): Ctrl+] / Ctrl+[ nudge one step,
    // Ctrl+Shift+] / Ctrl+Shift+[ jump to the extremes. Only enabled on the
    // Layout tab with a selection (updateSelectionActions), so they never
    // collide with the terminal in Run.
    m_bringToFrontAction = new QAction(tr("To Front"), this);
    m_bringToFrontAction->setEnabled(false);
    m_bringToFrontAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight));
    connect(m_bringToFrontAction, &QAction::triggered, m_dashboardGrid,
            &DashboardGrid::bringSelectedToFront);

    m_bringForwardAction = new QAction(tr("Forward"), this);
    m_bringForwardAction->setEnabled(false);
    m_bringForwardAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_BracketRight));
    connect(m_bringForwardAction, &QAction::triggered, m_dashboardGrid,
            &DashboardGrid::bringSelectedForward);

    m_sendBackwardAction = new QAction(tr("Backward"), this);
    m_sendBackwardAction->setEnabled(false);
    m_sendBackwardAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_BracketLeft));
    connect(m_sendBackwardAction, &QAction::triggered, m_dashboardGrid,
            &DashboardGrid::sendSelectedBackward);

    m_sendToBackAction = new QAction(tr("To Back"), this);
    m_sendToBackAction->setEnabled(false);
    m_sendToBackAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft));
    connect(m_sendToBackAction, &QAction::triggered, m_dashboardGrid,
            &DashboardGrid::sendSelectedToBack);

    m_groupAction = new QAction(tr("Group"), this);
    m_groupAction->setEnabled(false);
    m_groupAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_G));
    connect(m_groupAction, &QAction::triggered, m_dashboardGrid, &DashboardGrid::groupSelected);

    m_ungroupAction = new QAction(tr("Ungroup"), this);
    m_ungroupAction->setEnabled(false);
    m_ungroupAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));
    connect(m_ungroupAction, &QAction::triggered, m_dashboardGrid, &DashboardGrid::ungroupSelected);

    // The dashboard and devices undo stacks share one Undo/Redo pair through
    // m_undoGroup; onRibbonTabChanged() activates the visible tab's stack.
    // The devices stack joins in the constructor, after m_devicesGrid exists.
    m_undoGroup = new QUndoGroup(this);
    m_undoGroup->addStack(m_dashboardGrid->undoStack());
    m_undoAction = m_undoGroup->createUndoAction(this, tr("Undo"));
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_redoAction = m_undoGroup->createRedoAction(this, tr("Redo"));
    // QKeySequence::Redo is Ctrl+Y on Windows; also accept the Ctrl+Shift+Z
    // that editor users reach for.
    m_redoAction->setShortcuts(
        {QKeySequence::Redo, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});

    connect(m_dashboardGrid, &DashboardGrid::selectionChanged, this,
            &MainWindow::onSelectionChanged);
    connect(m_dashboardGrid->undoStack(), &QUndoStack::indexChanged, this,
            &MainWindow::refreshPropertiesPanel);
    // The layers panel's row list needs to resync on anything that could add/
    // remove/rename/reorder an item -- itemsChanged() covers add/remove/type-
    // change/load, indexChanged() covers everything else that goes through
    // the undo stack (rename, z-order, and their own undo/redo), same
    // reasoning as the refreshPropertiesPanel hook right above.
    connect(m_dashboardGrid, &DashboardGrid::itemsChanged, this, &MainWindow::refreshLayersPanel);
    connect(m_dashboardGrid->undoStack(), &QUndoStack::indexChanged, this,
            &MainWindow::refreshLayersPanel);
    // Every config edit goes through the undo stack, so this one hook
    // re-derives the subscriptions after any of them.
    connect(m_dashboardGrid->undoStack(), &QUndoStack::indexChanged, this,
            &MainWindow::refreshWidgetSubscriptions);
    // Toggling or changing Settings > Dashboard's subscribe rate override
    // needs every already-open widget resubscribed at the new rate, not just
    // widgets created afterward.
    connect(&AppSettings::instance(), &AppSettings::dashboardPreferencesChanged, this,
            &MainWindow::refreshWidgetSubscriptions);
    // Telemetry widgets subscribe as soon as they are built (insert or load).
    connect(m_dashboardGrid, &DashboardGrid::widgetCreated, this,
            &MainWindow::wireChartWidgetToTelemetry);
    connect(m_dashboardGrid, &DashboardGrid::widgetDataCleared, this,
            &MainWindow::onWidgetDataCleared);
    // The clipboard can change from a copySelected() call here, or from
    // another window/app entirely — either way, m_pasteAction's enabled
    // state needs to stay in sync with whether it's currently pasteable.
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this,
            &MainWindow::updateSelectionActions);

    m_addDeviceAction = new QAction(tr("Add Device"), this);
    m_addDeviceAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));
    connect(m_addDeviceAction, &QAction::triggered, this, &MainWindow::onAddDevice);

    // Wired to m_devicesGrid once it exists (right after its own
    // construction in MainWindow::MainWindow()) -- it isn't built yet at
    // this point, since buildRibbon() runs before it, same reason
    // m_removeAction above is wired straight to m_dashboardGrid but this one
    // can't be wired to m_devicesGrid here.
    m_removeDeviceAction = new QAction(tr("Remove Device"), this);
    m_removeDeviceAction->setEnabled(false);
    m_removeDeviceAction->setShortcut(QKeySequence::Delete);

    auto* dashboardPage = new QWidget(this);
    dashboardPage->setObjectName("ribbonPage");
    dashboardPage->setFixedHeight(kRibbonPageHeight);
    auto* dashboardLayout = new QHBoxLayout(dashboardPage);
    dashboardLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                        kRibbonPageMarginV);
    dashboardLayout->setSpacing(kRibbonGroupSpacing);

    // A read-only strip with every device's connection state.
    m_deviceStatusLabel = new QLabel(dashboardPage);
    m_deviceStatusLabel->setObjectName("deviceStatusLabel");
    m_deviceStatusLabel->setTextFormat(Qt::RichText);

    // Top-right, left of the lock: shows/hides m_layersPanel/m_propertiesPanel
    // on demand. Needed because updatePanelVisibility()'s usual "only while
    // something is selected or pinned" gating would otherwise leave both
    // panels -- Add Widget included, now that it lives in the Layers panel --
    // unreachable on an empty canvas. See onTogglePanelsClicked().
    m_togglePanelsButton = new QToolButton(dashboardPage);
    m_togglePanelsButton->setCheckable(true);
    m_togglePanelsButton->setChecked(m_panelsVisible);
    m_togglePanelsButton->setAutoRaise(true);
    m_togglePanelsButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_togglePanelsButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    connect(m_togglePanelsButton, &QToolButton::toggled, this, &MainWindow::onTogglePanelsClicked);

    // Developer mode only (applyUserMode()): picks which of the three
    // per-screen-size layouts to preview and edit. Stays during View as user.
    m_screenSizeButton = new QToolButton(this);
    m_screenSizeButton->setObjectName("screenSizeButton");
    m_screenSizeButton->setAutoRaise(true);
    m_screenSizeButton->setPopupMode(QToolButton::InstantPopup);
    m_screenSizeButton->setStyleSheet(
        "QToolButton#screenSizeButton::menu-indicator { image: none; width: 0px; }");
    m_screenSizeButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_screenSizeButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));

    m_screenSizeMenu = new QMenu(m_screenSizeButton);
    auto* screenSizeGroup = new QActionGroup(this);
    screenSizeGroup->setExclusive(true);
    const QVector<QPair<DashboardBreakpoint, QString>> screenSizeOptions = {
        {DashboardBreakpoint::Small, tr("Small")},
        {DashboardBreakpoint::Medium, tr("Medium")},
        {DashboardBreakpoint::Large, tr("Large")},
    };
    for (const auto& option : screenSizeOptions) {
        auto* action = m_screenSizeMenu->addAction(option.second);
        action->setCheckable(true);
        action->setData(int(option.first));
        screenSizeGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, breakpoint = option.first]() {
            onScreenSizeBreakpointSelected(breakpoint);
        });
    }

    m_screenSizeButton->setMenu(m_screenSizeMenu);

    // Canvas height +/-, Small/Medium only: grows the canvas past the device
    // screen one step at a time. No grid signal follows, so each click runs
    // applyBreakpointViewport() itself.
    m_canvasShrinkButton = new QToolButton(dashboardPage);
    m_canvasShrinkButton->setAutoRaise(true);
    m_canvasShrinkButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_canvasShrinkButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    m_canvasShrinkButton->setToolTip(tr("Shrink the canvas"));
    connect(m_canvasShrinkButton, &QToolButton::clicked, this, [this]() {
        m_dashboardGrid->shrinkCanvasHeight();
        applyBreakpointViewport();
    });

    m_canvasGrowButton = new QToolButton(dashboardPage);
    m_canvasGrowButton->setAutoRaise(true);
    m_canvasGrowButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_canvasGrowButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    m_canvasGrowButton->setToolTip(tr("Grow the canvas"));
    connect(m_canvasGrowButton, &QToolButton::clicked, this, [this]() {
        m_dashboardGrid->growCanvasHeight();
        applyBreakpointViewport();
    });

    // Grid precision -- how finely the active workspace's grid snaps (see
    // DashboardGrid::setGridPrecision()). A menu of whole multiples only, so
    // switching never moves a widget; behind the padlock like the canvas
    // +/- buttons (see updateCanvasHeightButtons()).
    m_gridPrecisionButton = new QToolButton(dashboardPage);
    m_gridPrecisionButton->setObjectName("gridPrecisionButton");
    m_gridPrecisionButton->setAutoRaise(true);
    m_gridPrecisionButton->setPopupMode(QToolButton::InstantPopup);
    m_gridPrecisionButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_gridPrecisionButton->setStyleSheet(
        "QToolButton#gridPrecisionButton::menu-indicator { image: none; width: 0px; }");
    m_gridPrecisionButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_gridPrecisionMenu = new QMenu(m_gridPrecisionButton);
    auto* gridPrecisionGroup = new QActionGroup(this);
    gridPrecisionGroup->setExclusive(true);
    for (int precision : DashboardGrid::gridPrecisionOptions()) {
        auto* action = m_gridPrecisionMenu->addAction(
            precision == 1 ? tr("Grid 1× (standard)") : tr("Grid %1×").arg(precision));
        action->setCheckable(true);
        action->setData(precision);
        gridPrecisionGroup->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, precision]() { onGridPrecisionSelected(precision); });
    }
    m_gridPrecisionButton->setMenu(m_gridPrecisionMenu);
    // Also fires when a workspace switch or project load brings in another
    // precision, so the button always shows the workspace on screen.
    connect(m_dashboardGrid, &DashboardGrid::gridPrecisionChanged, this,
            [this](int) { updateGridPrecisionButton(); });

    // Top-right lock toggle: turns the Dashboard tab's canvas into the old
    // Layout tab's editable mode in place, instead of that being a separate
    // tab. See onEditModeToggled() for what flipping it actually does.
    m_editModeButton = new QToolButton(dashboardPage);
    m_editModeButton->setCheckable(true);
    m_editModeButton->setAutoRaise(true);
    m_editModeButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_editModeButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    connect(m_editModeButton, &QToolButton::toggled, this, &MainWindow::onEditModeToggled);

    // In m_statusRow, not the ribbon: fullscreen hides the ribbon's tab
    // strip but never m_statusRow.
    m_fullscreenButton = new QToolButton(this);
    m_fullscreenButton->setCheckable(true);
    m_fullscreenButton->setAutoRaise(true);
    m_fullscreenButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_fullscreenButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    m_fullscreenButton->setToolTip(tr("Fullscreen dashboard (F11)"));
    connect(m_fullscreenButton, &QToolButton::toggled, this, &MainWindow::onFullscreenToggled);
    // Inserted just left of m_statusMessageLabel (rather than appended, which
    // would land it in the permanent group on the right) -- see this
    // constructor's own comment on m_statusRow for why indexOf() rather than
    // a fixed index.
    {
        auto* statusRowLayout = qobject_cast<QHBoxLayout*>(m_statusRow->layout());
        statusRowLayout->insertWidget(statusRowLayout->indexOf(m_statusMessageLabel),
                                      m_fullscreenButton);
    }

    // Window-level shortcuts (not menu items) so they keep working once the
    // menu bar is hidden while fullscreen (see onFullscreenToggled). Routed
    // through the button itself rather than duplicating onFullscreenToggled's
    // logic here.
    auto* fullscreenAction = new QAction(this);
    fullscreenAction->setShortcut(QKeySequence(Qt::Key_F11));
    addAction(fullscreenAction);
    connect(fullscreenAction, &QAction::triggered, m_fullscreenButton, &QToolButton::toggle);

    auto* exitFullscreenAction = new QAction(this);
    exitFullscreenAction->setShortcut(QKeySequence(Qt::Key_Escape));
    addAction(exitFullscreenAction);
    connect(exitFullscreenAction, &QAction::triggered, this, [this]() {
        if (m_fullscreenButton->isChecked()) {
            m_fullscreenButton->setChecked(false);
        }
    });

    // Window-level, same reasoning as fullscreen/exitFullscreen above --
    // browser/editor-style tab cycling (Ctrl+Tab forward, Ctrl+Shift+Tab
    // back) through WorkspaceManager's own list order. m_workspaceStrip
    // doesn't exist yet at this point (built last in the constructor) but
    // these only fire on a later keypress, well after construction finishes.
    auto* nextWorkspaceAction = new QAction(this);
    nextWorkspaceAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab));
    addAction(nextWorkspaceAction);
    connect(nextWorkspaceAction, &QAction::triggered, this, [this]() { cycleWorkspace(1); });

    auto* previousWorkspaceAction = new QAction(this);
    previousWorkspaceAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab));
    addAction(previousWorkspaceAction);
    connect(previousWorkspaceAction, &QAction::triggered, this, [this]() { cycleWorkspace(-1); });

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const ThemePalette&) { updateRibbonIcons(); });

    // Back to the Home tab -- the only way there in User mode, where the tab
    // row is hidden.
    m_homeButton = new QToolButton(dashboardPage);
    m_homeButton->setObjectName(QStringLiteral("homeButton"));
    m_homeButton->setAutoRaise(true);
    m_homeButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    m_homeButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    connect(m_homeButton, &QToolButton::clicked, this, &MainWindow::showHomeTab);
    dashboardLayout->addWidget(m_homeButton);
    dashboardLayout->addWidget(m_deviceStatusLabel);
    dashboardLayout->addStretch();
    dashboardLayout->addWidget(m_togglePanelsButton);
    dashboardLayout->addWidget(m_gridPrecisionButton);
    dashboardLayout->addWidget(m_canvasShrinkButton);
    dashboardLayout->addWidget(m_canvasGrowButton);
    dashboardLayout->addWidget(m_editModeButton);

    // Initial refreshDeviceStatusLabel() call happens once m_devicesGrid
    // exists (buildRibbon() runs before it -- see the constructor); this
    // just keeps it live across a later theme change (dot colors).
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const ThemePalette&) { refreshDeviceStatusLabel(); });

    auto* devicesPage = new QWidget(this);
    devicesPage->setObjectName("ribbonPage");
    devicesPage->setFixedHeight(kRibbonPageHeight);
    auto* devicesLayout = new QHBoxLayout(devicesPage);
    devicesLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                      kRibbonPageMarginV);
    devicesLayout->setSpacing(kRibbonGroupSpacing);

    devicesLayout->addWidget(
        Ribbon::createButtonGroup(devicesPage, {m_addDeviceAction, m_removeDeviceAction}));
    devicesLayout->addStretch();

    auto* ribbon = new Ribbon(this);
    // Home's row is built empty: it only hosts the options button (see
    // updateChromeVisibility()); everything else is on the page itself.
    auto* homeRibbonPage = new QWidget(this);
    homeRibbonPage->setObjectName("ribbonPage");
    homeRibbonPage->setFixedHeight(kRibbonPageHeight);
    m_homeTabIndex = ribbon->addTab(tr("Home"), homeRibbonPage);
    m_dashboardTabIndex = ribbon->addTab(tr("Dashboard"), dashboardPage);
    m_devicesTabIndex = ribbon->addTab(tr("Devices"), devicesPage);

    connect(ribbon, &Ribbon::currentTabChanged, this, &MainWindow::onRibbonTabChanged);
    connect(ribbon, &Ribbon::tabCloseRequested, this, &MainWindow::onLogTabCloseRequested);

    m_ribbon = ribbon;

    // Icon refresh also synchronizes chrome visibility, so the ribbon must exist.
    updateRibbonIcons();

    // Ctrl+1/2 jump to the fixed Dashboard/Devices tabs -- window-level so
    // they keep working with the menu bar hidden (same as fullscreen above).
    // Ctrl+Tab is already taken for workspace cycling, so digits it is.
    const QVector<QKeyCombination> fixedTabChords = {Qt::CTRL | Qt::Key_1, Qt::CTRL | Qt::Key_2};
    const QVector<int> fixedTabIndices = {m_dashboardTabIndex, m_devicesTabIndex};
    for (int i = 0; i < fixedTabChords.size(); ++i) {
        auto* action = new QAction(this);
        action->setShortcut(QKeySequence(fixedTabChords[i]));
        addAction(action);
        const int tabIndex = fixedTabIndices[i];
        connect(action, &QAction::triggered, this, [this, tabIndex]() {
            if (developerUiActive() || tabIndex == m_dashboardTabIndex) {
                m_ribbon->setCurrentIndex(tabIndex);
            }
        });
    }

    return ribbon;
}

void MainWindow::updateRibbonIcons() {
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    // Appends " (shortcut)" to an action's tooltip when it has one bound, so
    // every ribbon button advertises its key the way Remove/Copy/Paste
    // already did by hand.
    const auto withKey = [](const QString& tip, const QAction* action) {
        const QString keys = action->shortcut().toString(QKeySequence::NativeText);
        return keys.isEmpty() ? tip : QStringLiteral("%1 (%2)").arg(tip, keys);
    };

    m_addWidgetAction->setIcon(makePlusIcon(palette.textPrimary));
    m_addWidgetAction->setToolTip(withKey(tr("Add widget"), m_addWidgetAction));
    m_removeAction->setIcon(makeMinusIcon(palette.danger));
    m_removeAction->setToolTip(
        tr("Remove selected widget (%1)")
            .arg(m_removeAction->shortcut().toString(QKeySequence::NativeText)));
    if (m_homeButton) {
        m_homeButton->setIcon(IconLibrary::instance().icon(QStringLiteral("lucide:house"),
                                                           palette.textPrimary, kRibbonIconSize));
        m_homeButton->setToolTip(tr("Home"));
    }
    m_addDeviceAction->setIcon(makePlusIcon(palette.textPrimary));
    m_addDeviceAction->setToolTip(withKey(tr("Add device"), m_addDeviceAction));
    m_removeDeviceAction->setIcon(makeMinusIcon(palette.danger));
    m_removeDeviceAction->setToolTip(
        tr("Remove selected device (%1)")
            .arg(m_removeDeviceAction->shortcut().toString(QKeySequence::NativeText)));
    m_openLogFileAction->setIcon(makeFolderIcon(palette.textPrimary));
    m_openLogFileAction->setToolTip(withKey(tr("Open a .blog log file"), m_openLogFileAction));
    m_copyAction->setIcon(makeCopyIcon(palette.textPrimary));
    m_copyAction->setToolTip(tr("Copy selected widget (%1)")
                                 .arg(m_copyAction->shortcut().toString(QKeySequence::NativeText)));
    m_pasteAction->setIcon(makePasteIcon(palette.textPrimary));
    m_pasteAction->setToolTip(
        tr("Paste as a new widget (%1)")
            .arg(m_pasteAction->shortcut().toString(QKeySequence::NativeText)));
    m_bringToFrontAction->setIcon(makeBringToFrontIcon(palette.textPrimary));
    m_bringToFrontAction->setToolTip(withKey(tr("Bring to front"), m_bringToFrontAction));
    m_bringForwardAction->setIcon(makeBringForwardIcon(palette.textPrimary));
    m_bringForwardAction->setToolTip(withKey(tr("Bring forward"), m_bringForwardAction));
    m_sendBackwardAction->setIcon(makeSendBackwardIcon(palette.textPrimary));
    m_sendBackwardAction->setToolTip(withKey(tr("Send backward"), m_sendBackwardAction));
    m_sendToBackAction->setIcon(makeSendToBackIcon(palette.textPrimary));
    m_sendToBackAction->setToolTip(withKey(tr("Send to back"), m_sendToBackAction));
    m_groupAction->setIcon(makeGroupIcon(palette.textPrimary));
    m_groupAction->setToolTip(
        withKey(tr("Group — lock the selected widgets' positions together"), m_groupAction));
    m_ungroupAction->setIcon(makeUngroupIcon(palette.textPrimary));
    m_ungroupAction->setToolTip(withKey(
        tr("Ungroup — let the selected widgets move independently again"), m_ungroupAction));
    // No explicit setToolTip(): QAction falls back to text(), which
    // QUndoStack keeps updated with the pending command's description
    // (e.g. "Undo Move Widget"); the shortcut still shows up in the menu/
    // button via QAction::shortcut(), it's just not spelled out in the text.
    m_undoAction->setIcon(makeArrowIcon(palette.textPrimary, /*pointingLeft=*/true));
    m_redoAction->setIcon(makeArrowIcon(palette.textPrimary, /*pointingLeft=*/false));
    m_fullscreenButton->setIcon(
        makeFullscreenIcon(palette.textPrimary, m_fullscreenButton->isChecked()));
    if (m_workspaceStrip) {
        m_workspaceStrip->updateIcons(palette.textPrimary, palette.accent);
    }
    m_optionsButton->setIcon(makeOptionsIcon(palette.textPrimary));
    updateEditModeIcon();
    updateTogglePanelsIcon();
    syncBreakpointChrome();
}

void MainWindow::removeRibbonTab(int index) {
    if (m_optionsButton->parentWidget() == m_ribbon->pageAt(index)) {
        m_optionsButton->parentWidget()->layout()->removeWidget(m_optionsButton);
        static_cast<QHBoxLayout*>(m_chromeTopBar->layout())->insertWidget(0, m_optionsButton);
    }
    // Same rescue for the compact-chrome screen-size selector; the next
    // updateChromeVisibility() moves it on to whichever page is current.
    if (m_screenSizeButton->parentWidget() == m_ribbon->pageAt(index)) {
        m_screenSizeButton->parentWidget()->layout()->removeWidget(m_screenSizeButton);
        restoreScreenSizeButtonToStatusRow();
    }
    m_ribbon->removeTab(index);
}

void MainWindow::updateEditModeIcon() {
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    // Always textPrimary, like m_fullscreenButton's own icon (see
    // makeFullscreenIcon's call site below). Buttons have no checked fill
    // (stylesheet.cpp), so on/off is conveyed by the padlock's shape
    // (open/closed), not by the background.
    m_editModeButton->setIcon(makeLockIcon(palette.textPrimary, !m_editModeEnabled));
    m_editModeButton->setToolTip(m_editModeEnabled
                                     ? tr("Disable editing — lock the dashboard layout")
                                     : tr("Enable editing — rearrange the dashboard layout"));
}

void MainWindow::updateTogglePanelsIcon() {
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    // Always textPrimary -- same reasoning as updateEditModeIcon() above.
    m_togglePanelsButton->setIcon(makePanelsIcon(palette.textPrimary, m_panelsVisible));
    m_togglePanelsButton->setToolTip(m_panelsVisible ? tr("Hide the Layers/Properties panels")
                                                     : tr("Show the Layers/Properties panels"));
}

void MainWindow::onRibbonTabChanged(int index) {
    m_dashboardTabActive = index == m_dashboardTabIndex;
    updateNavigationChrome(index);
    m_devicesTabActive = index == m_devicesTabIndex;
    // Matched by ribbon page pointer rather than by index, same reasoning as
    // m_openLogTabs: the OTA tab is closable, so its index shifts whenever
    // another closable tab is added/removed. Computed here (not just below,
    // where activeContent needs it too) so it's already correct by the time
    // updateDeviceSelectionActions() runs a few lines down.
    QWidget* currentPage = m_ribbon->pageAt(index);
    m_otaTabActive = currentPage != nullptr && currentPage == m_otaTabPage;
    m_dashboardGrid->setEditMode(editingActive());
    setTouchScroll(m_dashboardScrollArea, !editingActive());
    m_addWidgetAction->setEnabled(editingActive());
    m_togglePanelsButton->setEnabled(editingActive());
    // The canvas +/- buttons are gated by editingActive() too (see its own
    // comment) -- switching tabs can flip it just like the padlock can.
    syncBreakpointChrome();
    // Ctrl+Z/Ctrl+Y (m_undoAction/m_redoAction) are created from m_undoGroup,
    // not either stack directly -- flip which one is "active" here so they
    // always undo/redo whatever the visible tab actually shows. The
    // Dashboard tab displays the dashboard in both its read-only and
    // editable modes, so either way it falls through to its stack.
    m_undoGroup->setActiveStack(m_devicesTabActive ? m_devicesGrid->undoStack()
                                                   : m_dashboardGrid->undoStack());
    updatePanelVisibility();
    updateSelectionActions();
    updateDeviceSelectionActions();

    if (index == m_dashboardTabIndex) {
        refreshDeviceStatusLabel();
        // The canvas only gets its real size once this tab's layout runs,
        // after the show events this switch posts.
        if (m_deviceBreakpointPending) {
            QTimer::singleShot(0, this, &MainWindow::applyPendingDeviceBreakpoint);
        }
    }

    // The content area shows the canvas, the Devices grid or the current log
    // tab (matched by ribbon page, see m_openLogTabs).
    QWidget* activeContent = m_subscriptionsWorkspaceActive
                                 ? static_cast<QWidget*>(m_subscriptionsTable)
                                 : static_cast<QWidget*>(m_dashboardScrollArea);
    if (index == m_devicesTabIndex) {
        activeContent = m_devicesGrid;
    } else if (index == m_homeTabIndex && m_homePage != nullptr) {
        activeContent = m_homePage;
    } else if (m_otaTabActive) {
        activeContent = m_otaTab;
    } else if (currentPage != nullptr && currentPage == m_btpMonitorTabPage) {
        activeContent = m_btpMonitorTab;
    } else if (currentPage != nullptr) {
        for (const OpenLogTab& tab : m_openLogTabs) {
            if (tab.ribbonPage == currentPage) {
                activeContent = tab.viewer;
                break;
            }
        }
    }
    // Home refreshes itself when shown (HomePage::shown): refreshed here,
    // before the switch, it was still hidden and the refresh was skipped --
    // a robot connected on the Devices tab still read "Connecting".
    m_contentStack->setCurrentWidget(activeContent);

    // Only generate OTA status-poll HTTP traffic while its tab is actually
    // the visible one.
    if (m_otaTab != nullptr) {
        m_otaTab->setActive(m_otaTabActive);
    }
}

void MainWindow::onEditModeToggled(bool enabled) {
    m_editModeEnabled = enabled;
    updateEditModeIcon();
    // Same follow-up calls onRibbonTabChanged() makes for m_dashboardTabActive
    // -- editingActive() folds both flags together, so flipping either one
    // needs the same refresh.
    m_dashboardGrid->setEditMode(editingActive());
    setTouchScroll(m_dashboardScrollArea, !editingActive());
    m_addWidgetAction->setEnabled(editingActive());
    m_togglePanelsButton->setEnabled(editingActive());
    // The canvas +/- buttons are locked behind the padlock too -- see their
    // own comment in updateCanvasHeightButtons().
    syncBreakpointChrome();
    updatePanelVisibility();
    updateSelectionActions();
}

}  // namespace traceview
