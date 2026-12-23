// MainWindow, construction, startup, status/notifications, window events, About/Shortcuts/Debug.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMoveEvent>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "aboutdialog.h"
#include "appnavbar.h"
#include "agent/agentbridgeserver.h"
#include "agent/toolregistry.h"
#include "agentapptools.h"
#include "core/scriptbridgehost.h"
#include "backend/backend.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "blediscoveryservice.h"
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "dashboard/widgets/textboardwidget.h"
#include "debugchartswindow.h"
#include "deviceconnection.h"
#include "devicepreviewframe.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationhistorywindow.h"
#include "diagnostics/notificationlog.h"
#include "diagram/diagramscriptruntime.h"
#include "donatedialog.h"
#include "startuploadingoverlay.h"
#include "logs/logviewer.h"
#include "homepage.h"
#include "ota/otaclient.h"
#include "ota/otatab.h"
#include "paneldockcontroller.h"
#include "preferences/appsettings.h"
#include "project/projectstore.h"
#include "project/workspacemanager.h"
#include "protocol/btpbackend.h"
#include "protocol/manifestclient.h"
#include "protocol/manifeststore.h"
#include "ribbon.h"
#include "serialwidgetbridge.h"
#include "shortcutsdialog.h"
#include "theme/dialogchrome.h"
#include "theme/dialogpresenter.h"
#include "traceview/version.h"
#include "updater/updatechecker.h"
#include "updater/updatedownloader.h"
#include "crash/sessionmarker.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif
#include "paletteeditordialog.h"
#include "notificationbell.h"
#include "notificationlistview.h"
#include "notificationpanel.h"
#include "notificationtoasts.h"

#include "applog.h"

#include "propertiespanel.h"
#include "layerspanel.h"
#include <QUndoGroup>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(tr("TraceView v%1").arg(kVersion));
    resize(1024, 640);
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    // Reopen at the size/place the window was closed at -- maximized on the
    // very first run. The startup dashboard picks its breakpoint from the
    // window's width, and Developer mode never re-picks it on resize, so a
    // window always starting at 1024 px opened every project as a tablet.
    if (!restoreGeometry(QSettings().value(kWindowGeometrySettingsKey).toByteArray())) {
        setWindowState(Qt::WindowMaximized);
    }
#endif

    // Diagnostics buffers first: buildMenus()/buildRibbon() below wire actions
    // that open views onto these, and every DeviceConnection created later
    // feeds them.
    m_notificationLog = new NotificationLog(this);
    m_frameLog = new FrameLog(this);

    // Self-update (see lib/updater). Wired once here regardless of whether
    // Settings ▸ Updates has ever been opened -- the startup check below
    // needs both to exist independently of that tab's lifecycle.
    m_updateChecker = new UpdateChecker(this);
    connect(m_updateChecker, &UpdateChecker::updateAvailable, this, &MainWindow::onUpdateAvailable);
    connect(m_updateChecker, &UpdateChecker::upToDate, this, &MainWindow::onUpdateUpToDate);
    connect(m_updateChecker, &UpdateChecker::checkFailed, this, &MainWindow::onUpdateCheckFailed);
    m_updateDownloader = new UpdateDownloader(this);
    connect(m_updateDownloader, &UpdateDownloader::finished, this,
            &MainWindow::onUpdateDownloadFinished);
    connect(m_updateDownloader, &UpdateDownloader::failed, this,
            &MainWindow::onUpdateDownloadFailed);
#if !defined(TRACEVIEW_FLATPAK_BUILD)
    QTimer::singleShot(5000, this, &MainWindow::maybeCheckForUpdatesOnStartup);
#endif

    // Built before buildMenus()/buildRibbon(), which append buttons to them.
    // Reparented into m_appShell at the end of the constructor.
    m_chromeTopBar = new QWidget(this);
    auto* chromeTopBarLayout = new QHBoxLayout(m_chromeTopBar);
    chromeTopBarLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                           kRibbonPageMarginV);
    chromeTopBarLayout->setSpacing(kRibbonGroupSpacing);
    // Keep the compact options menu against the left edge.
    chromeTopBarLayout->addStretch();

    m_statusRow = new QWidget(this);
    // Matched by lib/theme/stylesheet.cpp's own QStatusBar rule (shared via
    // a combined selector) so this looks exactly like the native status bar
    // it replaced -- same background/border-top/text color.
    m_statusRow->setObjectName("statusRow");
    auto* statusRowLayout = new QHBoxLayout(m_statusRow);
    statusRowLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                        kRibbonPageMarginV);
    statusRowLayout->setSpacing(kRibbonGroupSpacing);
    // Stands in for QStatusBar's own transient message area AND this row's
    // stretch at once (see showStatusMessage()'s comment in mainwindow.h) --
    // added first so it already sits between wherever the "normal" widgets
    // (inserted to its left, by index, below) and the "permanent" ones
    // (appended to its right, further down) end up.
    m_statusMessageLabel = new QLabel(m_statusRow);
    m_statusMessageLabel->setTextFormat(Qt::PlainText);
    m_statusMessageLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    statusRowLayout->addWidget(m_statusMessageLabel, /*stretch=*/1);
    m_statusMessageTimer = new QTimer(this);
    m_statusMessageTimer->setSingleShot(true);
    connect(m_statusMessageTimer, &QTimer::timeout, m_statusMessageLabel, &QLabel::clear);

    buildMenus();

    // The manifest cache is consulted by every BtpBackend through one
    // process-wide ManifestStore; Settings owns the two switches.
    const auto applyManifestCachePreferences = [] {
        ManifestStore::instance().setEnabled(AppSettings::instance().manifestCacheEnabled());
        ManifestStore::instance().setSkipOnHello(
            AppSettings::instance().manifestCacheSkipOnHello());
    };
    applyManifestCachePreferences();
    connect(&AppSettings::instance(), &AppSettings::connectionPreferencesChanged, this,
            applyManifestCachePreferences);

    m_dashboardGrid = new DashboardGrid(this);

    // A device with several ways to connect (Device::extraLinks) dials all of
    // them at once while it is not live, and keeps whichever comes up first
    // -- see tickDeviceLinkCycles(). A one-second tick is plenty.
    m_deviceLinkCycleTimer = new QTimer(this);
    m_deviceLinkCycleTimer->setInterval(1000);
    connect(m_deviceLinkCycleTimer, &QTimer::timeout, this, &MainWindow::tickDeviceLinkCycles);
    m_deviceLinkCycleTimer->start();
    // The Settings window itself is built on demand (onOpenSettings) -- but
    // the recent-files cap it exposes lives in QSettings and has to stay
    // trimmed whether or not that window is open.
    connect(&AppSettings::instance(), &AppSettings::generalPreferencesChanged, this, [this] {
        QSettings settings;
        QStringList files = settings.value(kRecentFilesSettingsKey).toStringList();
        while (files.size() > AppSettings::instance().recentProjectsLimit()) {
            files.removeLast();
        }
        settings.setValue(kRecentFilesSettingsKey, files);
        updateRecentFilesMenu();
    });

    // Wires control-widget commands and the serial monitor/terminal to
    // whichever device each widget's own config currently targets -- see
    // core/serialwidgetbridge.h. Resolved lazily via m_deviceConnections
    // (empty right now; devices are added later via the Devices tab), so
    // construction order relative to onDeviceAdded() doesn't matter.
    m_serialWidgetBridge = new SerialWidgetBridge(
        m_dashboardGrid, [this](const QString& id) { return m_deviceConnections.value(id); }, this);

    Ribbon* ribbon = buildRibbon();
    buildLayersPanel();
    buildPropertiesPanel();

    // The canvas fills the row; the side panels float over it (placed by
    // m_dockController), so docking one never shrinks the canvas, which
    // would resize every widget (positions are canvas fractions). A
    // QDockWidget would take layout space and the full window height.
    m_contentRow = new QWidget(this);
    auto* contentLayout = new QHBoxLayout(m_contentRow);
    m_contentLayout = contentLayout;
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    // The Devices tab swaps this whole area for m_devicesGrid instead of
    // sharing the row with the canvas -- unlike the layers/properties
    // panels above, DevicesGrid isn't subject to DashboardGrid's
    // fraction-of-canvas geometry, so a plain QStackedWidget (real layout
    // space, not a float) is fine here.
    m_devicesGrid = new DevicesGrid(this);
    m_undoGroup->addStack(m_devicesGrid->undoStack());
    connect(m_removeDeviceAction, &QAction::triggered, this, &MainWindow::onRemoveDeviceRequested);
    connect(m_devicesGrid, &DevicesGrid::selectionChanged, this,
            &MainWindow::updateDeviceSelectionActions);
    // Keeps m_deviceConnections (one DeviceConnection per Device -- see
    // core/deviceconnection.h) in lockstep with m_devicesGrid's own list.
    connect(m_devicesGrid, &DevicesGrid::deviceAdded, this, &MainWindow::onDeviceAdded);
    connect(m_devicesGrid, &DevicesGrid::deviceRemoved, this, &MainWindow::onDeviceRemoved);
    // Deleting a hub that other devices ride is refused rather than cascaded
    // (see DevicesGrid::removeDevice). Say which devices depend on it: "it
    // has children" leaves the person hunting for them, and the whole reason
    // not to cascade is that they should choose what happens to each.
    connect(m_devicesGrid, &DevicesGrid::removeBlockedByChildren, this,
            [this](const QString&, const QStringList& childNames) {
                postStatus(
                    tr("This device carries %n other device(s) (%1). Remove or repoint them first.",
                       nullptr, int(childNames.size()))
                        .arg(childNames.join(tr(", "))),
                    8000, StatusSeverity::Warning);
            });
    connect(m_devicesGrid, &DevicesGrid::deviceUpdated, this, &MainWindow::onDeviceUpdated);
    connect(m_devicesGrid, &DevicesGrid::deviceLiveStateChanged, this,
            &MainWindow::onDeviceLiveStateChanged);
    connect(m_devicesGrid, &DevicesGrid::configDialogActiveChanged, this,
            [this](const QString& deviceId, bool active) {
                if (DeviceConnection* connection = m_deviceConnections.value(deviceId)) {
                    connection->setReconnectPaused(active);
                }
            });
    connect(m_devicesGrid, &DevicesGrid::connectToggleRequested, this,
            &MainWindow::onDeviceConnectToggleRequested);
    connect(m_devicesGrid, &DevicesGrid::scriptRequested, this,
            &MainWindow::onDeviceScriptRequested);
    connect(m_devicesGrid, &DevicesGrid::toolsRequested, this,
            &MainWindow::onDeviceToolsRequested);
    // A TraceKit device's panel follows its connection, and its clock is set
    // from this computer once per connection (btp -time_sync applies it only
    // when the device has no time from the internet).
    connect(m_devicesGrid, &DevicesGrid::deviceLiveStateChanged, this, [this](const Device& device) {
        if (TraceKitDialog* dialog = m_traceKitDialogs.value(device.id)) {
            dialog->setConnected(device.connected);
        }
        if (!device.connected) {
            m_traceKitClockSynced.remove(device.id);
        }
    });
    connect(m_devicesGrid, &DevicesGrid::deviceReportedInfoChanged, this, [this](const QString& id) {
        const QVector<Device> reporting = m_devicesGrid->devices();
        const Device* reporter = findDevice(reporting, id);
        const QString endpoint = reporter ? reportedOtaEndpoint(*reporter) : QString();
        if (!endpoint.isEmpty()) {
            m_lastOtaEndpoints.insert(id, endpoint);
        }
        for (const Device& device : m_devicesGrid->devices()) {
            if (device.id != id || !device.connected || !isTraceKitDevice(device.reportedInfo) ||
                m_traceKitClockSynced.contains(id)) {
                continue;
            }
            if (DeviceConnection* target = m_deviceConnections.value(id)) {
                m_traceKitClockSynced.insert(id);
                target->backend()->runCommand(
                    QStringLiteral("btp -time_sync %1").arg(QDateTime::currentSecsSinceEpoch()),
                    [](bool, const QString&) {});
            }
        }
    });
    // DevicesGrid can't enumerate ports itself (traceview_devices doesn't
    // depend on QSerialPort, see lib/CMakeLists.txt) -- MainWindow supplies
    // the live list DeviceConfigDialog's port combo offers.
#ifdef TRACEVIEW_ENABLE_SERIAL
    m_devicesGrid->setPortListProvider(&currentSerialPorts);
#endif
    // Same reasoning as setPortListProvider() above, for the USB device
    // combo -- DevicesGrid can't enumerate HID devices itself
    // (traceview_devices doesn't depend on hidapi, see lib/CMakeLists.txt).
#ifdef TRACEVIEW_ENABLE_USB_HID
    m_devicesGrid->setUsbDeviceListProvider([]() -> QVector<UsbDeviceOption> {
        QVector<UsbDeviceOption> options;
        const QVector<UsbHidManager::DeviceInfo> devices = UsbHidManager::availableDevices();
        options.reserve(devices.size());
        for (const UsbHidManager::DeviceInfo& device : devices) {
            options.append({device.path, device.label});
        }
        return options;
    });
#endif
#ifdef TRACEVIEW_ENABLE_BLE
    // Same reasoning as setUsbDeviceListProvider() above: DevicesGrid can't
    // scan for BLE peripherals itself (traceview_devices doesn't depend on
    // Qt6::Bluetooth, see lib/CMakeLists.txt). Unlike the two synchronous
    // OS-query providers above, this is push/toggle-based (see
    // MainWindow::onBleScanToggled()) -- a scan runs for as long as the
    // dialog leaves it on, not a one-shot list.
    m_devicesGrid->setBleScanToggleHandler([this](bool start) { onBleScanToggled(start); });
    m_devicesGrid->setBleDeviceListProvider([this]() { return m_bleDiscoveredDevices; });
#endif
    // Every config entering the dashboard is bound by name from here on --
    // see resolveWidgetBinding(). Installed once m_devicesGrid exists, which
    // it reads to find each config's device.
    m_dashboardGrid->setBindingResolver(
        [this](const QJsonObject& config) { return resolveWidgetBinding(config); });
    // Same reasoning as setPortListProvider() above: DevicesGrid can't reach
    // a Backend itself (traceview_devices doesn't depend on
    // traceview_protocol), so MainWindow supplies the gear icon's "Reported
    // catalog" list from whichever DeviceConnection is live for that id.
    m_devicesGrid->setTopicCatalogProvider(
        [this](const QString& deviceId) -> QVector<CatalogTopicInfo> {
            DeviceConnection* connection = m_deviceConnections.value(deviceId);
            return connection ? connection->backend()->catalogTopics()
                              : QVector<CatalogTopicInfo>();
        });
    // A disconnected device's dialog shows what its last connection
    // described, from the manifest cache. The cache is keyed by source_id:
    // a hub link knows it offline, a direct link only from its own
    // HELLO_RESULT -- so failing that, the robot is found by the name its
    // cached source_info reports.
    m_devicesGrid->setCachedDescriptionProvider(
        [this](const QString& deviceId) -> CachedDeviceDescription {
            CachedDeviceDescription out;
            const QVector<Device> devices = m_devicesGrid->devices();
            const Device* device = findDevice(devices, deviceId);
            if (device == nullptr) {
                return out;
            }
            quint32 sourceId = deviceSelfSourceId(*device);
            if (sourceId == 0) {
                sourceId = ManifestClient::cachedSourceNamed(
                    device->robotName.isEmpty() ? device->name : device->robotName);
            }
            BtpBackend::cachedDescription(sourceId, &out.topics, &out.info);
            return out;
        });
    // The gear icon's "Robot source_id" combo. Unlike the three providers
    // above this one is polled for as long as the dialog stays open (see
    // DevicesGrid::handleConfigRequested) -- peers appear, go offline and
    // age continuously over the hub's own telemetry, so a one-shot fetch
    // would show a snapshot that is stale by the time it is read.
    m_devicesGrid->setHubPeerListProvider(
        [this](const QString& parentDeviceId) { return hubPeersFor(parentDeviceId); });
    refreshDeviceStatusLabel();  // starts empty ("No devices configured")
    refreshPropertiesPanelDevices();

    // widgetResizable: the grid's width follows the viewport (never a
    // horizontal scrollbar) while its minimumHeight may exceed it, so a
    // Small/Medium canvas taller than the device scrolls inside the device
    // frame, as on a phone.
    m_dashboardScrollArea = new QScrollArea(m_contentRow);
    m_dashboardScrollArea->setWidget(m_dashboardGrid);
    m_dashboardScrollArea->setWidgetResizable(true);
    m_dashboardScrollArea->setFrameShape(QFrame::NoFrame);
    m_dashboardScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // applyBreakpointViewport()'s canvas-height-multiplier math reads this
    // viewport's own height -- re-run it whenever that height changes for
    // ANY reason (not just a breakpoint change): a window resize, the device
    // frame clamping to a different available area, etc. (see eventFilter()).
    m_dashboardScrollArea->viewport()->installEventFilter(this);
    connect(m_dashboardGrid, &DashboardGrid::breakpointChanged, this,
            &MainWindow::syncBreakpointChrome);
    connect(m_dashboardGrid, &DashboardGrid::breakpointChanged, this,
            &MainWindow::applyBreakpointViewport);
    connect(m_dashboardGrid, &DashboardGrid::canvasHeightChanged, this,
            &MainWindow::applyBreakpointViewport);

    m_contentStack = new QStackedWidget(m_contentRow);
    m_contentStack->addWidget(m_dashboardScrollArea);
    m_contentStack->addWidget(m_devicesGrid);
    m_subscriptionsTable = new QTreeWidget(m_contentStack);
    m_subscriptionsTable->setObjectName("subscriptionsWorkspace");
    m_subscriptionsTable->setRootIsDecorated(false);
    m_subscriptionsTable->setAlternatingRowColors(false);
    // One column: every row is one centered string (refreshSubscriptionsTable()).
    m_subscriptionsTable->setColumnCount(1);
    m_subscriptionsTable->setHeaderHidden(true);
    m_subscriptionsTable->setFrameShape(QFrame::NoFrame);
    m_subscriptionsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_subscriptionsTable->setFocusPolicy(Qt::NoFocus);
    m_subscriptionsTable->setStyleSheet(
        "QTreeWidget#subscriptionsWorkspace { background: transparent; border: none; }"
        "QTreeWidget#subscriptionsWorkspace::item { padding: 8px 16px; border: none;"
        " background: transparent; }"
        "QTreeWidget#subscriptionsWorkspace::item:hover { background: transparent; }");
    m_contentStack->addWidget(m_subscriptionsTable);
    buildHomePage();
    // Each log opened via onOpenLogFile() (File > Open Log Offline) gets its
    // own LogViewer, added here on demand -- see m_openLogTabs.
    contentLayout->addWidget(m_contentStack);

    // Not in contentLayout: m_dockController places them over the canvas;
    // their header drags them to an edge or into a floating window.
    m_layersPanel->setParent(m_contentRow);
    m_propertiesPanel->setParent(m_contentRow);
    m_contentRow->installEventFilter(this);

    m_dockController = new PanelDockController(m_contentRow, this, this);
    m_dockController->registerPanel(m_layersPanel, "layers", DockEdge::Left);
    m_dockController->registerPanel(m_propertiesPanel, "properties", DockEdge::Right);
    // The bell's panel: same docking as the two above, but its visibility is
    // its own (the bell), never the edit-mode gate -- see updatePanelVisibility().
    m_notificationPanel = new NotificationPanel(m_notificationLog, m_contentRow);
    m_notificationPanel->hide();
    m_notificationPanel->setPinned(AppSettings::instance().notificationPanelPinned());
    m_dockController->registerPanel(m_notificationPanel, "notifications", DockEdge::Right);
    connect(m_notificationPanel, &NotificationPanel::dismissRequested, this,
            [this] { setNotificationPanelOpen(false); });
    connect(m_notificationPanel->listView(), &NotificationListView::closeRequested, this,
            [this] { setNotificationPanelOpen(false); });
    connect(m_notificationPanel->listView(), &NotificationListView::historyRequested, this,
            &MainWindow::onShowNotificationHistory);
    connect(m_notificationPanel->listView(), &NotificationListView::pinToggled, this,
            [](bool pinned) { AppSettings::instance().setNotificationPanelPinned(pinned); });
    connect(&AppSettings::instance(), &AppSettings::notificationPreferencesChanged, this, [this] {
        m_notificationPanel->setPinned(AppSettings::instance().notificationPanelPinned());
        applyNotificationPush();
    });
    // Whatever arrives while the panel is open is seen right away.
    connect(m_notificationLog, &NotificationLog::entryAdded, this, [this] {
        if (m_notificationPanelOpen) m_notificationLog->markAllRead();
    });
    m_dockController->restoreState();
    connect(m_dockController, &PanelDockController::dragFinished, this,
            &MainWindow::updatePanelVisibility);

    // m_appShell holds everything shown (m_chromeTopBar, ribbon,
    // m_contentRow, m_statusRow); m_devicePreviewFrame frames it, so the
    // preview shows the real compact chrome.
    m_appShell = new QWidget(this);
    auto* appShellLayout = new QVBoxLayout(m_appShell);
    appShellLayout->setContentsMargins(0, kRibbonTopMargin, 0, 0);
    appShellLayout->setSpacing(0);
    appShellLayout->addWidget(m_chromeTopBar);
    appShellLayout->addWidget(ribbon);
    appShellLayout->addWidget(m_contentRow, /*stretch=*/1);
    appShellLayout->addWidget(m_statusRow);

    // Frames m_appShell -- the WHOLE app -- inside a device-shaped viewport
    // for a manual Small/Medium preview, or lets it fill the window exactly
    // for Large/User mode (see applyBreakpointViewport()). Sits directly
    // under central's own layout now, in place of [ribbon, m_contentRow]
    // being added there directly.
    m_devicePreviewFrame = new DevicePreviewFrame(this);
    m_devicePreviewFrame->setContentWidget(m_appShell);
    // Embedded dialogs (see DialogPresenter) overlay m_appShell rather than
    // the whole window, so a Small/Medium preview shows them inside the
    // device frame; setEmbedded() follows compactChromeActive() in
    // updateChromeVisibility().
    DialogPresenter::setHost(m_appShell);

    auto* central = new QWidget(this);
    auto* centralLayout = new QVBoxLayout(central);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);
    centralLayout->addWidget(m_devicePreviewFrame, /*stretch=*/1);
    setCentralWidget(central);

    // currentTabChanged is connected after the first tab was added, so the
    // initial tab never reached onRibbonTabChanged(): run it once now that
    // everything it touches exists.
    onRibbonTabChanged(ribbon->currentIndex());

    // Workspace navigation and manual preview size stay at the right of the footer.
    buildWorkspaceStrip();
    m_statusRow->layout()->addWidget(m_screenSizeButton);

    // The bell sits just left of the screen-size button: the corner the
    // pop-up cards come from, and m_statusRow survives fullscreen.
    m_notificationBell = new NotificationBell(m_notificationLog, m_statusRow);
    m_notificationPanel->setToggleButton(m_notificationBell);
    connect(m_notificationBell, &QToolButton::toggled, this, &MainWindow::setNotificationPanelOpen);
    {
        auto* statusRowLayout = qobject_cast<QHBoxLayout*>(m_statusRow->layout());
        statusRowLayout->insertWidget(statusRowLayout->indexOf(m_screenSizeButton),
                                      m_notificationBell);
    }
    m_appNavBar->setNotificationLog(m_notificationLog);
    // A panel pinned last time comes back open -- once the chrome (phone or
    // desktop) is settled, and never as a Page on a phone.
    QTimer::singleShot(0, this, [this] {
        if (AppSettings::instance().notificationPanelPinned() && !compactChromeActive()) {
            setNotificationPanelOpen(true);
        }
    });

    // The native QStatusBar this row replaced showed one of these in its
    // bottom-right corner by default (sizeGripEnabled() defaults to true,
    // and nothing here ever turned it off) -- added last so it lands at the
    // far right, past m_screenSizeButton, same corner it occupied before.
    m_statusRow->layout()->addWidget(new QSizeGrip(m_statusRow));

    // Created after everything else in m_appShell so it stacks above the
    // ribbon row and the dashboard; embedded dialogs, created later, still
    // cover it. Placed over m_contentRow by positionNotificationToasts().
    m_notificationToasts = new NotificationToasts(m_appShell);
    // A card is a way into the panel: every notification is there.
    connect(m_notificationToasts, &NotificationToasts::cardClicked, this,
            [this] { setNotificationPanelOpen(true); });
    m_appShell->installEventFilter(this);
    // The ribbon's bottom edge moves when its tab row is shown/hidden.
    m_ribbon->installEventFilter(this);

    // Apply the mode the app starts in (User, or a developer login
    // UserModeManager resumed from the last run) once now so the Devices
    // tab and edit-mode lock are already right before the window is ever
    // shown, then react to any later login/logout the same way.
    connect(&UserModeManager::instance(), &UserModeManager::modeChanged, this,
            &MainWindow::applyUserMode);
    applyUserMode(UserModeManager::instance().mode());

    // Keeps every connected hub child's online/offline (and robot-reboot
    // detection) current off the dongle's hub.peers, independent of whether a
    // config dialog is open -- see reconcileHubChildPresence().
    m_hubPeerReconcileTimer = new QTimer(this);
    m_hubPeerReconcileTimer->setInterval(1000);
    connect(m_hubPeerReconcileTimer, &QTimer::timeout, this,
            &MainWindow::reconcileHubChildPresence);
    m_hubPeerReconcileTimer->start();

    m_agentTools = new ToolRegistry(this);
    AgentAppTools::registerTools(this, m_agentTools);
    if (QCoreApplication::arguments().contains(QString::fromLatin1(kAgentBridgeArgument))) {
        AppSettings::instance().allowAgentBridgeThisRun();
    }
    connect(&AppSettings::instance(), &AppSettings::agentPreferencesChanged, this,
            &MainWindow::syncAgentBridge);
    connect(&AppSettings::instance(), &AppSettings::agentPreferencesChanged, this,
            &MainWindow::syncScriptBridge);

    // Building the startup dashboard blocks the event loop, so a cover goes
    // up first and the load only starts once that cover has been painted
    // (plus a beat for the frame to reach the screen) -- otherwise the
    // window sat blank until the widgets appeared. The fallback timer covers
    // a window that never gets painted (hidden, or no real screen).
    m_startupOverlay = new StartupLoadingOverlay(this);
    connect(m_startupOverlay, &StartupLoadingOverlay::firstPainted, this, [this] {
        QTimer::singleShot(30, this, &MainWindow::finishStartup);
    });
    QTimer::singleShot(3000, this, &MainWindow::finishStartup);
}

void MainWindow::finishStartup() {
    if (!m_startupOverlay) {
        return;
    }
    openStartupDashboard();
    delete m_startupOverlay;
    m_startupOverlay = nullptr;
    // The app opens on Home, with the startup dashboard already loaded
    // behind it: a robot that connects by itself in the next seconds takes
    // the user straight there (see onDeviceConnectionStateChanged()).
    showHomeTab();
    m_homeAutoLeaveUntilMs = QDateTime::currentMSecsSinceEpoch() + 15000;
    // Only now: a tool call before this would edit the placeholder dashboard
    // the startup one is about to replace.
    syncAgentBridge();
    syncScriptBridge();
}

void MainWindow::syncScriptBridge() {
    if (m_startupOverlay) {
        return;  // finishStartup() calls back once the devices are set up
    }
    const AppSettings& settings = AppSettings::instance();
    const quint16 port = quint16(settings.scriptBridgePort());
    if (m_scriptBridge &&
        (!settings.scriptBridgeEnabled() || m_scriptBridge->server()->port() != port)) {
        delete m_scriptBridge;
        m_scriptBridge = nullptr;
        if (!settings.scriptBridgeEnabled()) {
            postStatus(tr("Script bridge is off."), 3000);
            return;
        }
    }
    if (!settings.scriptBridgeEnabled() || m_scriptBridge) {
        return;
    }
    m_scriptBridge = new ScriptBridgeHost(this);
    QString error;
    if (!m_scriptBridge->start(port, &error)) {
        delete m_scriptBridge;
        m_scriptBridge = nullptr;
        postStatus(tr("Script bridge could not start on port %1: %2").arg(port).arg(error), 6000,
                   StatusSeverity::Warning);
        return;
    }
    postStatus(tr("Script bridge listening on 127.0.0.1:%1.").arg(port), 4000);
    connect(m_scriptBridge->server(), &ScriptBridgeServer::clientConnected, this,
            [this](const QString& peer) {
                postStatus(tr("Script connected to the bridge: %1").arg(peer), 4000,
                           StatusSeverity::Success);
            });
    connect(m_scriptBridge->server(), &ScriptBridgeServer::clientDisconnected, this,
            [this](const QString& peer) {
                postStatus(tr("Script disconnected from the bridge: %1").arg(peer), 3000);
            });
}

void MainWindow::syncAgentBridge() {
    if (m_startupOverlay) {
        return;  // finishStartup() calls back once the dashboard is up
    }
    const bool wanted = AppSettings::instance().agentBridgeActive();
    if (!wanted) {
        if (m_agentBridge) {
            delete m_agentBridge;
            m_agentBridge = nullptr;
            m_agentHardwareAllowed = false;
            postStatus(tr("AI assistant access is off."), 3000);
        }
        return;
    }
    if (m_agentBridge) {
        return;
    }
    m_agentBridge = new AgentBridgeServer(m_agentTools, this);
    QString error;
    if (!m_agentBridge->start(&error)) {
        delete m_agentBridge;
        m_agentBridge = nullptr;
        postStatus(tr("AI assistant access could not start: %1").arg(error), 6000,
                   StatusSeverity::Warning);
        return;
    }
    connect(m_agentBridge, &AgentBridgeServer::clientConnected, this, [this](const QString& name) {
        postStatus(tr("AI assistant connected: %1").arg(name.isEmpty() ? tr("unknown") : name),
                   4000, StatusSeverity::Success);
    });
    connect(m_agentBridge, &AgentBridgeServer::clientDisconnected, this,
            [this](const QString& name) {
                postStatus(
                    tr("AI assistant disconnected: %1").arg(name.isEmpty() ? tr("unknown") : name),
                    3000);
            });
}

MainWindow::~MainWindow() {
    // First: it reads the devices and their connections (as a friend).
    delete m_scriptBridge;
    m_scriptBridge = nullptr;
    // The dashboard's widgets are deleted later, as QObject children, i.e.
    // after this class's own members are gone -- so their destroyed()
    // handlers (which drop a subscription reference, see
    // wireChartWidgetToTelemetry) must be taken down here, while
    // m_widgetSubscriptions still exists. Only signals *from* each widget are
    // disconnected; the fieldSample connections into them are unaffected.
    for (auto it = m_widgetSubscriptions.constBegin(); it != m_widgetSubscriptions.constEnd();
         ++it) {
        disconnect(it.key(), nullptr, this, nullptr);
    }
    m_widgetSubscriptions.clear();
    for (auto it = m_consumerSubscriptions.constBegin(); it != m_consumerSubscriptions.constEnd();
         ++it) {
        disconnect(it.key(), nullptr, this, nullptr);
    }
    m_consumerSubscriptions.clear();
    // Likewise the connections, which close (and say so) as they are deleted.
    // The name is not optional before Qt 6.3 (the AppImage is built with 6.2).
    const auto connections = findChildren<DeviceConnection*>(QString(), Qt::FindDirectChildrenOnly);
    for (DeviceConnection* connection : connections) {
        connection->disconnect(this);
        connection->backend()->disconnect(this);
    }
    // The same for the open TraceKit panels, also children of this window.
    for (const QPointer<TraceKitDialog>& dialog : std::as_const(m_traceKitDialogs)) {
        if (dialog) disconnect(dialog, nullptr, this, nullptr);
    }
    m_traceKitDialogs.clear();
    // Same reason: an undo stack with commands in it clears itself as it is
    // deleted, and says so through indexChanged().
    for (QUndoStack* stack : {m_dashboardGrid->undoStack(), m_devicesGrid->undoStack()}) {
        disconnect(stack, nullptr, this, nullptr);
    }
}

void MainWindow::notify(const QString& text, int timeoutMs, StatusSeverity severity,
                        const QString& source) {
    m_notificationLog->append({QDateTime::currentDateTime(), text, severity, source});
    const AppSettings& settings = AppSettings::instance();
    const bool popsUp = notificationPopsUp(
        severity, settings.notificationPopups() == AppSettings::NotificationPopups::BellOnly,
        settings.notificationErrorPopups(), m_notificationPanelOpen);
    if (!popsUp) {
        return;
    }
    if (m_notificationToasts) {
        positionNotificationToasts();
        m_notificationToasts->post(text, timeoutMs, severity, source);
    } else {
        showStatusMessage(text, timeoutMs);  // before the constructor built the overlay
    }
}

void MainWindow::postStatus(const QString& text, int timeoutMs, StatusSeverity severity,
                            const QString& source) {
    notify(text, timeoutMs, severity, source);

    // Every status-bar message funnels through here regardless of which
    // device/subsystem raised it (session established/failed, subscription
    // rejections, update results...) -- logging it here, once, captures all
    // of that for free instead of instrumenting each call site separately.
    const QString line = source.isEmpty() ? text : QStringLiteral("[%1] %2").arg(source, text);
    switch (severity) {
        case StatusSeverity::Info:
        case StatusSeverity::Success:
            qCInfo(lcApp).noquote() << line;
            break;
        case StatusSeverity::Warning:
            qCWarning(lcApp).noquote() << line;
            break;
        case StatusSeverity::Error:
            qCCritical(lcApp).noquote() << line;
            break;
    }
}

void MainWindow::showStatusMessage(const QString& text, int timeoutMs) {
    m_statusMessageLabel->setText(text);
    // Restart rather than a fresh QTimer::singleShot() each call: a bare
    // singleShot() from an earlier, still-pending call would otherwise fire
    // on its own original schedule and clear a message that replaced it in
    // the meantime -- stop()+start() here cancels that pending clear the
    // same way QStatusBar::showMessage() itself does internally.
    m_statusMessageTimer->stop();
    if (timeoutMs > 0) {
        m_statusMessageTimer->start(timeoutMs);
    }
}

void MainWindow::setNotificationPanelOpen(bool open) {
    m_notificationPanelOpen = open;
    if (m_notificationBell) {
        const QSignalBlocker blocker(m_notificationBell);
        m_notificationBell->setChecked(open);
    }
    if (open) {
        m_notificationLog->markAllRead();
        // Every card on screen is in the panel now.
        if (m_notificationToasts) m_notificationToasts->clear();
    }
    if (compactChromeActive()) {
        if (open && !m_notificationPage) {
            auto* page = new QDialog(this);
            page->setAttribute(Qt::WA_DeleteOnClose);
            page->setWindowTitle(tr("Notifications"));
            QVBoxLayout* layout = DialogChrome::setupRootLayout(page);
            auto* view = new NotificationListView(m_notificationLog, /*showPin=*/false, page);
            layout->addWidget(view, 1);
            connect(view, &NotificationListView::closeRequested, page, &QDialog::reject);
            connect(view, &NotificationListView::historyRequested, this,
                    &MainWindow::onShowNotificationHistory);
            // Forget the page before closing the panel: otherwise that call
            // reject()s this same page again, which finishes again, and so on
            // until the stack overflows.
            connect(page, &QDialog::finished, this, [this] {
                m_notificationPage = nullptr;
                setNotificationPanelOpen(false);
            });
            m_notificationPage = page;
            DialogPresenter::show(page, DialogPresenter::Style::Page);
        } else if (!open && m_notificationPage) {
            m_notificationPage->reject();
        }
        return;
    }
    if (!open && m_notificationPanel->isVisible() && m_notificationPanel->isPinned()) {
        // Closing a pinned panel (its X, the bell) unpins it: otherwise it
        // would come back open on the next start.
        AppSettings::instance().setNotificationPanelPinned(false);
    }
    updatePanelVisibility();
}

void MainWindow::applyNotificationPush() {
    if (!m_contentLayout || !m_notificationPanel) {
        return;
    }
    QMargins margins;
    const bool push = m_notificationPanel->isVisible() && m_notificationPanel->isPinned() &&
                      AppSettings::instance().notificationPinStyle() ==
                          AppSettings::NotificationPinStyle::Push;
    if (push) {
        // The panel's own geometry, not a thickness: another panel sharing
        // the edge may sit outside it.
        const QRect panel = m_notificationPanel->geometry();
        switch (m_dockController->edgeOf(m_notificationPanel)) {
            case DockEdge::Left:
                margins.setLeft(panel.right() + 1);
                break;
            case DockEdge::Right:
                margins.setRight(m_contentRow->width() - panel.left());
                break;
            case DockEdge::Top:
                margins.setTop(panel.bottom() + 1);
                break;
            case DockEdge::Bottom:
                margins.setBottom(m_contentRow->height() - panel.top());
                break;
            case DockEdge::Floating:
                break;
        }
    }
    if (m_contentLayout->contentsMargins() != margins) {
        m_contentLayout->setContentsMargins(margins);
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_contentRow && event->type() == QEvent::Resize) {
        positionOverlayPanels();
        positionNotificationToasts();
    } else if ((watched == m_appShell || watched == m_ribbon) &&
               (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
        positionNotificationToasts();
    } else if (watched == m_dashboardScrollArea->viewport() && event->type() == QEvent::Resize) {
        // Re-derives the canvas-height-multiplier pixel math, which reads
        // this viewport's current height -- see applyBreakpointViewport().
        applyBreakpointViewport();
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::positionNotificationToasts() {
    if (!m_notificationToasts || !m_contentRow) {
        return;
    }
    m_notificationToasts->setArea(
        QRect(m_contentRow->mapTo(m_appShell, QPoint(0, 0)), m_contentRow->size()));
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    // Starting straight on the Dashboard: it has a real size once this first
    // show's layout pass is done.
    if (m_deviceBreakpointPending) {
        QTimer::singleShot(0, this, &MainWindow::applyPendingDeviceBreakpoint);
    }
    if (!m_floatingPanelsPositioned) {
        m_floatingPanelsPositioned = true;
        m_dockController->applyFloatingPositions();
    }
}

void MainWindow::moveEvent(QMoveEvent* event) {
    QMainWindow::moveEvent(event);
    // Floating panels follow only a user dragging the window (WindowNoState):
    // a maximize/fullscreen move jumps to the screen corner and its way back
    // is no symmetric move, so following it pushed panels off-screen.
    if (m_floatingPanelsPositioned && windowState() == Qt::WindowNoState) {
        m_dockController->trackWindowMoved(event->pos() - event->oldPos());
    }
}

#if defined(Q_OS_WIN)
// Windows-only workaround, part 2 of 3 -- see onFullscreenToggled(). While a
// maximized window is leaving fullscreen, Qt asks Windows to place it at its
// small "normal" rectangle before maximizing it; that request is rewritten
// here to the maximized rectangle, so the window never shows up small.
bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
    if (m_leavingFullscreenToMaximized) {
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_WINDOWPOSCHANGING) {
            // Set by Windows on the maximize itself, which must go through
            // untouched. Not in the SDK headers.
            constexpr UINT kSwpStateChanged = 0x8000;
            auto* pos = reinterpret_cast<WINDOWPOS*>(msg->lParam);
            if (!(pos->flags & (SWP_NOSIZE | kSwpStateChanged))) {
                pos->x = m_maximizedFrame.x();
                pos->y = m_maximizedFrame.y();
                pos->cx = m_maximizedFrame.width();
                pos->cy = m_maximizedFrame.height();
            }
        }
    }
    return QMainWindow::nativeEvent(eventType, message, result);
}
#endif

void MainWindow::closeEvent(QCloseEvent* event) {
    // Quitting to install an update: both were asked before it started.
    if (!m_quittingToUpdate && installRunning() && !confirmStopInstall(this)) {
        event->ignore();
        return;
    }
    if (!m_quittingToUpdate && !confirmDiscardChanges(tr("Close"))) {
        event->ignore();
        return;
    }
    // Answered above for the whole application: the open panels must not ask
    // again, or keep it from quitting.
    for (const QPointer<TraceKitDialog>& dialog : std::as_const(m_traceKitDialogs)) {
        if (dialog) dialog->setCloseGuard({});
    }
    // Full screen is left out: the window reopens as it was before it.
    QSettings().setValue(kWindowGeometrySettingsKey,
                         isFullScreen() ? m_preFullscreenGeometry : saveGeometry());
    QMainWindow::closeEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    applyAutoBreakpoint();
}

void MainWindow::onShowNotificationHistory() {
    if (!m_notificationWindow) {
        m_notificationWindow = new NotificationHistoryWindow(m_notificationLog, this);
    }
    DialogPresenter::show(m_notificationWindow, DialogPresenter::Style::Page);
}

void MainWindow::onAbout() {
    AboutDialog dialog(this);
    DialogPresenter::exec(dialog, DialogPresenter::Style::Card);
}

void MainWindow::onShowKeyboardShortcuts() {
    using Row = ShortcutsDialog::Row;
    using Section = ShortcutsDialog::Section;

    // An action's live binding(s), joined for the few actions that carry more
    // than one (Redo), rendered in the platform's own notation.
    const auto keysOf = [](const QAction* action) {
        QStringList parts;
        const QList<QKeySequence> sequences = action->shortcuts();
        for (const QKeySequence& sequence : sequences) {
            parts << sequence.toString(QKeySequence::NativeText);
        }
        return parts.join(QStringLiteral("  ·  "));
    };
    const auto stdKeys = [](QKeySequence::StandardKey key) {
        return QKeySequence(key).toString(QKeySequence::NativeText);
    };
    const auto chord = [](Qt::KeyboardModifiers mods, Qt::Key key) {
        return QKeySequence(QKeyCombination(mods, key)).toString(QKeySequence::NativeText);
    };

    QVector<Section> sections;

    sections.append(Section{tr("Project"),
                            {Row{tr("New project"), stdKeys(QKeySequence::New)},
                             Row{tr("Open project"), stdKeys(QKeySequence::Open)},
                             Row{tr("Save project"), stdKeys(QKeySequence::Save)},
                             Row{tr("Save project as"), stdKeys(QKeySequence::SaveAs)},
                             Row{tr("Open log offline"), keysOf(m_openLogFileAction)},
                             Row{tr("Upload firmware (OTA)"), keysOf(m_openOtaTabAction)},
                             Row{tr("BTP traffic monitor"), keysOf(m_openBtpMonitorAction)},
                             Row{tr("Settings"), keysOf(m_openSettingsAction)}}});

    sections.append(Section{
        tr("Layout & widgets"),
        {Row{tr("Add widget"), keysOf(m_addWidgetAction)},
         Row{tr("Remove selected"), keysOf(m_removeAction)},
         Row{tr("Copy widget"), keysOf(m_copyAction)},
         Row{tr("Paste widget"), keysOf(m_pasteAction)},
         Row{tr("Bring forward / to front"),
             keysOf(m_bringForwardAction) + QStringLiteral("  ·  ") + keysOf(m_bringToFrontAction)},
         Row{tr("Send backward / to back"),
             keysOf(m_sendBackwardAction) + QStringLiteral("  ·  ") + keysOf(m_sendToBackAction)},
         Row{tr("Group / ungroup"),
             keysOf(m_groupAction) + QStringLiteral("  ·  ") + keysOf(m_ungroupAction)},
         Row{tr("Undo"), keysOf(m_undoAction)}, Row{tr("Redo"), keysOf(m_redoAction)}}});

    sections.append(Section{tr("Devices"),
                            {Row{tr("Add device"), keysOf(m_addDeviceAction)},
                             Row{tr("Remove device"), keysOf(m_removeDeviceAction)}}});

    sections.append(Section{
        tr("Serial monitor terminal"),
        {Row{tr("Switch device tab"), chord(Qt::ControlModifier, Qt::Key_Left) +
                                          QStringLiteral("  ·  ") +
                                          chord(Qt::ControlModifier, Qt::Key_Right)},
         Row{tr("Copy selection"), chord(Qt::ControlModifier, Qt::Key_C) + QStringLiteral("  ·  ") +
                                       chord(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C)},
         Row{tr("Send interrupt (SIGINT)"),
             tr("%1 (nothing selected)").arg(chord(Qt::ControlModifier, Qt::Key_C))},
         Row{tr("Paste into terminal"),
             chord(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_V)}}});

    sections.append(Section{
        tr("Navigation & view"),
        {Row{tr("Run / Layout / Devices tab"),
             chord(Qt::ControlModifier, Qt::Key_1) + QStringLiteral(" · ") +
                 chord(Qt::ControlModifier, Qt::Key_2) + QStringLiteral(" · ") +
                 chord(Qt::ControlModifier, Qt::Key_3)},
         Row{tr("Next / previous workspace"),
             chord(Qt::ControlModifier, Qt::Key_Tab) + QStringLiteral("  ·  ") +
                 chord(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_Tab)},
         Row{tr("Fullscreen dashboard"), chord(Qt::NoModifier, Qt::Key_F11)},
         Row{tr("Exit fullscreen"), chord(Qt::NoModifier, Qt::Key_Escape)},
         Row{tr("Notification history"), chord(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_H)},
         Row{tr("Keyboard shortcuts"), chord(Qt::NoModifier, Qt::Key_F1)}}});

    ShortcutsDialog dialog(sections, this);
    DialogPresenter::exec(dialog, DialogPresenter::Style::Page);
}

void MainWindow::onDonate() {
    DonateDialog dialog(this);
    DialogPresenter::exec(dialog, DialogPresenter::Style::Card);
}

void MainWindow::onDebug() {
    // Reuses the existing window (raised to the front) instead of stacking
    // up a new synthetic-data feed/timer every click -- m_debugChartsWindow
    // resets to null on its own once the user closes it (WA_DeleteOnClose +
    // QPointer, see mainwindow.h).
    if (!m_debugChartsWindow) {
        m_debugChartsWindow = new DebugChartsWindow(this);
    }
    DialogPresenter::show(m_debugChartsWindow, DialogPresenter::Style::Page);
}

void MainWindow::onFullscreenToggled(bool checked) {
    setUpdatesEnabled(false);
    if (checked) {
        // Qt saves both the normal geometry and the maximized state.
        // Capture before hiding chrome or entering fullscreen.
        m_preFullscreenGeometry = saveGeometry();
        m_wasMaximized = isMaximized();
#if defined(Q_OS_WIN)
        // Windows-only workaround, part 1 of 3 (see the exit branch below):
        // remember where the maximized window sits, and the rectangle
        // Windows would restore it to, while both can still be read.
        m_maximizedFrame = QRect();
        if (m_wasMaximized) {
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            RECT frame = {};
            WINDOWPLACEMENT placement = {};
            placement.length = sizeof(placement);
            if (GetWindowRect(hwnd, &frame) && GetWindowPlacement(hwnd, &placement)) {
                const RECT& normal = placement.rcNormalPosition;
                m_maximizedFrame = QRect(QPoint(frame.left, frame.top),
                                         QPoint(frame.right - 1, frame.bottom - 1));
                m_restoreFrame = QRect(QPoint(normal.left, normal.top),
                                       QPoint(normal.right - 1, normal.bottom - 1));
            }
        }
#endif
        // Through updateChromeVisibility(), which combines fullscreen with
        // compactChromeActive().
        updateChromeVisibility();
        showFullScreen();
        m_fullscreenButton->setToolTip(tr("Exit fullscreen (F11 / Esc)"));
    } else {
        // Same reasoning as the hide() above, in reverse: this must NOT
        // unconditionally bring the menu bar back if compactChromeActive()
        // is why it was down in the first place (Android, or a Developer-
        // mode preview left running through the fullscreen toggle).
        updateChromeVisibility();
#if defined(Q_OS_WIN)
        // WORKAROUND, Windows only: leaving fullscreen for a maximized
        // window, Qt (QWindowsWindow::setWindowState_sys) first shows the
        // small normal rectangle and then maximizes, a visible flash. During
        // the call nativeEvent() swaps in the maximized rectangle (part 2),
        // and the real restore rectangle is put back after (part 3). No
        // restoreGeometry(): on top of Qt's own it moves the window again.
        const bool toMaximized = m_wasMaximized && m_maximizedFrame.isValid();
        m_leavingFullscreenToMaximized = toMaximized;
        setWindowState(m_wasMaximized ? Qt::WindowMaximized : Qt::WindowNoState);
        m_leavingFullscreenToMaximized = false;
        if (toMaximized) {
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            WINDOWPLACEMENT placement = {};
            placement.length = sizeof(placement);
            if (GetWindowPlacement(hwnd, &placement)) {
                placement.rcNormalPosition = {m_restoreFrame.left(), m_restoreFrame.top(),
                                              m_restoreFrame.right() + 1,
                                              m_restoreFrame.bottom() + 1};
                SetWindowPlacement(hwnd, &placement);
            }
        }
#else
        setWindowState(m_wasMaximized ? Qt::WindowMaximized : Qt::WindowNoState);
        restoreGeometry(m_preFullscreenGeometry);
#endif
        m_fullscreenButton->setToolTip(tr("Fullscreen dashboard (F11)"));
    }
    setUpdatesEnabled(true);
    updateRibbonIcons();
    // The window jumped without carrying the floating panels (moveEvent()),
    // so one near an edge may now be off-screen or under it: clamped next
    // turn, once the screen geometry reads true.
    QMetaObject::invokeMethod(
        this, [this] { m_dockController->clampFloatingPanelsToScreen(); },
        Qt::QueuedConnection);
}

}  // namespace traceview
