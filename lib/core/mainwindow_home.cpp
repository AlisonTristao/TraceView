// MainWindow, the Home tab and adding nearby robots to the project.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QMessageBox>
#include <QSet>
#include <QSettings>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "appnavbar.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/topicsampledispatcher.h"
#include "deviceconnection.h"
#include "devices/devicesgrid.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "homepage.h"
#include "nearbyrobots.h"
#include "ota/otatab.h"
#include "project/dashboardgallery.h"
#include "project/projectstore.h"
#include "project/workspacemanager.h"
#include "ribbon.h"
#include "theme/dialogpresenter.h"
#include "traceview/version.h"
#include "updater/updatedownloader.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif
#include "iconpickerdialog.h"

#include "applog.h"

#include <QStackedWidget>

#include <QJsonArray>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::buildHomePage() {
    m_nearbyRobots = new NearbyRobotsService(this);
    // A deep scan leaves alone whatever this app is already dialing or
    // talking to (see NearbyRobotsService::setBusyTargetsProvider()).
    m_nearbyRobots->setBusyTargetsProvider([this]() {
        QSet<QString> busy;
        const auto addLink = [&busy](const DeviceLink& link) {
            if (!link.portName.isEmpty()) {
                busy.insert(link.portName);
            }
            if (!link.tcpHost.isEmpty()) {
                busy.insert(link.tcpHost);
            }
        };
        for (const Device& device : m_devicesGrid->devices()) {
            const DeviceConnection* connection = m_deviceConnections.value(device.id);
            if (connection == nullptr || !connection->wantsConnection()) {
                continue;
            }
            addLink(deviceLinkAt(effectiveDevice(device), 0));
            if (m_autoResolvedLinks.contains(device.id)) {
                addLink(m_autoResolvedLinks.value(device.id));
            }
        }
        for (const auto& probes : std::as_const(m_linkProbes)) {
            for (const LinkProbe& probe : probes) {
                addLink(probe.target);
            }
        }
        return busy;
    });
    m_nearbyRobots->setExtraTcpPortsProvider([this]() {
        QSet<quint16> ports;
        for (const Device& device : m_devicesGrid->devices()) {
            for (int i = 0; i < deviceLinkCount(device); ++i) {
                const DeviceLink link = deviceLinkAt(device, i);
                if (link.transportType == TransportType::Tcp && link.tcpPort != 0) {
                    ports.insert(link.tcpPort);
                }
            }
        }
        return ports;
    });

    m_homePage = new HomePage(m_nearbyRobots, m_contentStack);
    m_contentStack->addWidget(m_homePage);
    m_homePage->setDeveloperMode(developerUiActive());
    connect(m_homePage, &HomePage::openDashboardRequested, this, &MainWindow::showDashboardTab);
    connect(m_homePage, &HomePage::openWorkspaceRequested, this, [this](const QString& id) {
        showDashboardTab();
        switchToWorkspace(id);
    });
    connect(m_homePage, &HomePage::newProjectRequested, this, [this] {
        onNewProject();
        showDashboardTab();
    });
    connect(m_homePage, &HomePage::openProjectRequested, this, [this] {
        const QString before = ProjectStore::instance().currentPath();
        onOpenProject();
        if (ProjectStore::instance().currentPath() != before) {
            showDashboardTab();
        }
    });
    connect(m_homePage, &HomePage::openLogRequested, this, &MainWindow::onOpenLogFile);
    connect(m_homePage, &HomePage::manageGalleryRequested, this, [this] {
        const QString before = ProjectStore::instance().currentPath();
        onOpenGallery();
        if (ProjectStore::instance().currentPath() != before) {
            showDashboardTab();
        } else {
            refreshHomePage();
        }
    });
    const auto openPath = [this](const QString& path) {
        const QString before = ProjectStore::instance().currentPath();
        openRecentFile(path);
        if (ProjectStore::instance().currentPath() != before || before == path) {
            showDashboardTab();
        }
    };
    connect(m_homePage, &HomePage::openPathRequested, this, openPath);
    connect(m_homePage, &HomePage::openGalleryRequested, this,
            [openPath](const QString& name) { openPath(DashboardGallery::pathFor(name)); });
    // The gallery cards' "..." menu (Developer mode).
    connect(m_homePage, &HomePage::changeGalleryIconRequested, this,
            [this](const QString& name) {
                const GalleryEntryInfo info = DashboardGallery::info(name);
                IconPickerDialog picker(info.iconIsCustom ? info.icon : QString(), this);
                if (DialogPresenter::exec(picker, DialogPresenter::Style::Page) !=
                    QDialog::Accepted) {
                    return;
                }
                QString error;
                if (!DashboardGallery::setIcon(name, picker.selectedId(), &error)) {
                    DialogPresenter::warning(this, tr("Change Icon"), error);
                    return;
                }
                refreshHomePage();
            });
    connect(m_homePage, &HomePage::resetGalleryIconRequested, this, [this](const QString& name) {
        QString error;
        if (!DashboardGallery::setIcon(name, QString(), &error)) {
            DialogPresenter::warning(this, tr("Change Icon"), error);
            return;
        }
        refreshHomePage();
    });
    connect(m_homePage, &HomePage::renameGalleryRequested, this, [this](const QString& oldName) {
        bool ok = false;
        const QString newName =
            DialogPresenter::getText(this, tr("Rename Dashboard"), tr("New name:"),
                                     QLineEdit::Normal, oldName, &ok)
                .trimmed();
        if (!ok || newName == oldName) {
            return;
        }
        const QString oldPath = DashboardGallery::pathFor(oldName);
        QString error;
        if (!DashboardGallery::rename(oldName, newName, &error)) {
            DialogPresenter::warning(this, tr("Rename Dashboard"), error);
            return;
        }
        // Keep Save writing to the renamed file, not recreating the old one.
        if (ProjectStore::instance().currentPath() == oldPath) {
            ProjectStore::instance().setCurrentPath(DashboardGallery::pathFor(newName));
        }
        refreshHomePage();
    });
    connect(m_homePage, &HomePage::setDefaultGalleryRequested, this, [this](const QString& name) {
        DashboardGallery::setDefaultName(name);
        refreshHomePage();
    });
    connect(m_homePage, &HomePage::deleteGalleryRequested, this, [this](const QString& name) {
        if (DialogPresenter::question(
                this, tr("Delete Dashboard"),
                tr("Delete \"%1\" from the gallery? This can't be undone.").arg(name)) !=
            QMessageBox::Yes) {
            return;
        }
        const QString path = DashboardGallery::pathFor(name);
        QString error;
        if (!DashboardGallery::remove(name, &error)) {
            DialogPresenter::warning(this, tr("Delete Dashboard"), error);
            return;
        }
        // The dashboard stays on screen; its next Save asks where to go
        // instead of silently bringing the deleted entry back.
        if (ProjectStore::instance().currentPath() == path) {
            ProjectStore::instance().setCurrentPath({});
        }
        refreshHomePage();
    });
    connect(m_homePage, &HomePage::connectToggleRequested, this, [this](const QString& id) {
        m_homeAutoLeaveUntilMs = 0;  // the user is driving now
        onDeviceConnectToggleRequested(id);
        refreshHomePage();
    });
    connect(m_homePage, &HomePage::addRobotRequested, this,
            &MainWindow::addNearbyRobotToProject);
    connect(m_homePage, &HomePage::shown, this, &MainWindow::refreshHomePage);
}

void MainWindow::refreshHomePage() {
    if (m_homePage == nullptr || !m_homePage->isVisible()) {
        return;  // refreshed again when its tab is shown
    }
    const QVector<Device> devices = m_devicesGrid->devices();
    QVector<HomeDevice> rows;
    rows.reserve(devices.size());
    for (const Device& device : devices) {
        // Hub children ride a dongle: not something to find nearby.
        if (device.transportType == TransportType::HubChannel) {
            continue;
        }
        const Device live = effectiveDevice(device);
        HomeDevice row;
        row.id = device.id;
        row.name = device.name;
        row.robotName = device.robotName;
        row.serialPort = live.portName;
        row.tcpHost = live.tcpHost;
        row.bleAddress = live.bleAddress;
        row.connected = device.connected;
        const DeviceConnection* connection = m_deviceConnections.value(device.id);
        row.connecting =
            !device.connected && connection != nullptr && connection->wantsConnection();
        rows.append(row);
    }
    m_homePage->setDevices(rows);

    const QString path = ProjectStore::instance().currentPath();
    HomeProjectSummary summary;
    const QString galleryName = DashboardGallery::nameForPath(path);
    if (DashboardGallery::isBuiltInExample(path)) {
        summary.title = tr("Example dashboard");
    } else if (!galleryName.isEmpty()) {
        summary.title = galleryName;
    } else if (!path.isEmpty()) {
        summary.title = QFileInfo(path).completeBaseName();
    }
    summary.path = path;
    const QString activeId = WorkspaceManager::instance().activeId();
    for (const Workspace& workspace : WorkspaceManager::instance().workspaces()) {
        // Same count get_app_state reports: the live grid for the active
        // workspace, the saved layout for the others.
        const int widgets = workspace.id == activeId
                                ? m_dashboardGrid->items().size()
                                : workspace.dashboard.value("items").toArray().size();
        summary.workspaces.append({workspace.id, workspace.name, workspace.icon, widgets});
    }
    summary.devices = devices.size();
    summary.icon = ProjectStore::instance().section("gallery").value("icon").toString();
    m_homePage->setProjectSummary(summary);
    m_homePage->setRecentProjects(QSettings().value(kRecentFilesSettingsKey).toStringList());
    QVector<GalleryEntryInfo> gallery;
    for (const QString& name : DashboardGallery::names()) {
        gallery.append(DashboardGallery::info(name));
    }
    m_homePage->setGallery(gallery, DashboardGallery::defaultName(), path);
}

void MainWindow::showHomeTab() {
    if (m_homeTabIndex < 0) {
        return;
    }
    m_ribbon->setCurrentIndex(m_homeTabIndex);
    onRibbonTabChanged(m_homeTabIndex);
}

void MainWindow::showDashboardTab() {
    m_homeAutoLeaveUntilMs = 0;
    m_ribbon->setCurrentIndex(m_dashboardTabIndex);
    onRibbonTabChanged(m_dashboardTabIndex);
}

void MainWindow::addNearbyRobotToProject(const NearbyRobot& robot) {
    // A robot with a name is added the way the connections table's
    // "automatic" links work: each link finds the robot by its name every
    // time it dials (its IP changes on every reboot, its port when it is
    // replugged). An unnamed one keeps the exact target it was found at.
    const bool byName = !robot.name.isEmpty() && !robot.dongle;
    QVector<DeviceLink> links;
    if (!robot.serialPort.isEmpty()) {
        DeviceLink link;
        link.transportType = TransportType::Serial;
        link.portName = robot.serialPort;
        link.autoTarget = byName;
        links.append(link);
    }
    if (!robot.tcpHost.isEmpty()) {
        DeviceLink link;
        link.transportType = TransportType::Tcp;
        link.tcpHost = robot.tcpHost;
        link.tcpPort = robot.tcpPort != 0 ? robot.tcpPort : quint16(44300);
        link.autoTarget = byName;
        links.append(link);
    }
    if (!robot.bleAddress.isEmpty()) {
        DeviceLink link;
        link.transportType = TransportType::Ble;
        link.bleAddress = robot.bleAddress;
        link.autoTarget = byName;
        links.append(link);
    }
    if (links.isEmpty()) {
        return;
    }
    Device device;
    if (robot.dongle) {
        device.name = tr("Dongle");
    } else {
        device.name = byName ? robot.name : tr("Robot");
        device.robotName = robot.name;
    }
    device = deviceWithLink(device, links.first());
    device.autoTarget = links.first().autoTarget;
    device.extraLinks = links.mid(1);
    m_homeAutoLeaveUntilMs = 0;
    m_devicesGrid->addDevice(device);
    postStatus(tr("Added \"%1\" to the project.").arg(device.name), 4000);
    refreshHomePage();
}

void MainWindow::openStartupDashboard() {
    const QString path = DashboardGallery::startupPath();
    if (loadProjectFile(path)) {
        if (ProjectStore::instance().isFromNewerVersion()) {
            postStatus(newerProjectWarning(), 10000, StatusSeverity::Warning);
        }
        return;
    }
    // A broken gallery entry must never leave the app on an empty screen --
    // outside Developer mode there's no way to open anything else by hand.
    qCWarning(lcApp) << "Startup dashboard" << path
                     << "failed to load:" << ProjectStore::instance().lastError();
    if (!DashboardGallery::isBuiltInExample(path) &&
        !loadProjectFile(DashboardGallery::kBuiltInExamplePath)) {
        qCWarning(lcApp) << "Built-in example failed to load:"
                         << ProjectStore::instance().lastError();
    }
}

}  // namespace traceview
