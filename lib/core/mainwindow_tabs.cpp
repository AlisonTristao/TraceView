// MainWindow, closable tabs: offline logs, OTA, BTP monitor, settings, device tools and scripts.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "backend/backend.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "deviceconnection.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "diagnostics/btpmonitortab.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "diagram/diagramblockconfigdialog.h"
#include "diagram/diagramscriptruntime.h"
#include "logs/logviewer.h"
#include "homepage.h"
#include "ota/otaclient.h"
#include "ota/otadevicepanel.h"
#include "ota/otatab.h"
#include "ribbon.h"
#include "settingspage.h"
#include "theme/dialogchrome.h"
#include "theme/dialogpresenter.h"
#include "traceview/version.h"
#include "updater/updatechecker.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif
#include "paletteeditordialog.h"

#include <QStackedWidget>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::onOpenLogFile() {
    const QString path =
        QFileDialog::getOpenFileName(this, tr("Open Log File"), QString(), tr("BTP Log (*.blog)"));
    if (path.isEmpty()) {
        return;
    }
    openLogFile(path);
}

void MainWindow::openLogFile(const QString& path) {
    auto* viewer = new LogViewer(this);
    viewer->openFile(path);
    m_contentStack->addWidget(viewer);

    // Empty -- a log tab carries no ribbon buttons of its own, this page
    // just exists to give the tab a slot in Ribbon's own internal stack (and
    // a stable pointer m_openLogTabs can be looked back up by, see its
    // declaration in mainwindow.h).
    auto* page = new QWidget(this);
    page->setObjectName("ribbonPage");
    page->setFixedHeight(kRibbonPageHeight);

    const int index = m_ribbon->addTab(QFileInfo(path).fileName(), page, /*enabled=*/true, path,
                                       /*closable=*/true);
    m_openLogTabs.append({page, viewer});
    // Triggers Ribbon::currentTabChanged -> onRibbonTabChanged, which is
    // what actually swaps m_contentStack over to `viewer` (via the lookup
    // above) and resets edit mode/panels/undo group the same way switching
    // to any other non-Layout/Devices tab does.
    m_ribbon->setCurrentIndex(index);
}

void MainWindow::onLogTabCloseRequested(int index) {
    QWidget* page = m_ribbon->pageAt(index);
    // Checked first, before either this function or the singleton-tab close
    // handlers mutate the ribbon -- see onOtaTabCloseRequested()'s comment in
    // mainwindow.h for why this can't just be a second connection on the same
    // signal.
    if (page != nullptr && page == m_otaTabPage) {
        onOtaTabCloseRequested(index);
        return;
    }
    if (page != nullptr && page == m_btpMonitorTabPage) {
        onBtpMonitorTabCloseRequested(index);
        return;
    }
    for (int i = 0; i < m_openLogTabs.size(); ++i) {
        if (m_openLogTabs[i].ribbonPage != page) {
            continue;
        }
        LogViewer* viewer = m_openLogTabs[i].viewer;
        // Removed before removeRibbonTab() below, which -- if this tab is
        // the current one -- synchronously re-enters onRibbonTabChanged()
        // for whichever tab becomes current next; that lookup must not find
        // this entry anymore.
        m_openLogTabs.removeAt(i);
        removeRibbonTab(index);
        m_contentStack->removeWidget(viewer);
        viewer->deleteLater();
        break;
    }
}

void MainWindow::onOpenOtaTab() {
    if (m_otaTab != nullptr) {
        for (int i = 0; i < m_ribbon->count(); ++i) {
            if (m_ribbon->pageAt(i) == m_otaTabPage) {
                m_ribbon->setCurrentIndex(i);
                break;
            }
        }
        return;
    }

    m_otaTab = new OtaTab(this);
    m_otaTab->setDevices(m_devicesGrid->devices());
    m_otaTab->setKeyProvider([this](const QString& password) { return channelKeyFor(password); });
    // One-click update: the tab asks, the device's own session carries it.
    connect(m_otaTab, &OtaTab::recoveryRequested, this, [this](const QString& deviceId) {
        if (DeviceConnection* target = m_deviceConnections.value(deviceId)) {
            target->backend()->sendCommand(QByteArrayLiteral("btp -recovery"));
        }
    });
    connect(m_otaTab, &OtaTab::statusMessage, this,
            [this](const QString& text) { postStatus(text, 8000); });
    // Connected/disconnected and the reported "ota_endpoint" change what the
    // tab can do with a row; neither is an edit, so they come separately.
    connect(m_devicesGrid, &DevicesGrid::deviceLiveStateChanged, m_otaTab, &OtaTab::updateDevice);
    connect(m_devicesGrid, &DevicesGrid::deviceReportedInfoChanged, m_otaTab,
            [this](const QString& id) {
                for (const Device& device : m_devicesGrid->devices()) {
                    if (device.id == id) m_otaTab->updateDevice(device);
                }
            });
    // Same actions the Devices tab's page uses (buildRibbon()) -- adding a
    // device works identically regardless of which tab is visible, and
    // "remove" is dispatched by onRemoveDeviceRequested() to whichever tab's
    // own selection is current.
    connect(m_otaTab, &OtaTab::selectionChanged, this, &MainWindow::updateDeviceSelectionActions);
    m_contentStack->addWidget(m_otaTab);

    // Same shape as devicesPage in buildRibbon() -- one button group with
    // the shared Add/Remove Device actions, left-aligned.
    auto* page = new QWidget(this);
    page->setObjectName("ribbonPage");
    page->setFixedHeight(kRibbonPageHeight);
    auto* pageLayout = new QHBoxLayout(page);
    pageLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                   kRibbonPageMarginV);
    pageLayout->setSpacing(kRibbonGroupSpacing);
    pageLayout->addWidget(
        Ribbon::createButtonGroup(page, {m_addDeviceAction, m_removeDeviceAction}));
    pageLayout->addStretch();

    const int index =
        m_ribbon->addTab(tr("OTA Update"), page, /*enabled=*/true, QString(), /*closable=*/true);
    m_otaTabPage = page;
    m_ribbon->setCurrentIndex(index);
}

QString MainWindow::otaAddressOf(const Device& device) const {
    return otaAddressFor(device, m_lastOtaEndpoints.value(device.id));
}

bool MainWindow::installRunning() const {
    if (m_otaTab != nullptr && m_otaTab->uploading()) return true;
    for (const QPointer<TraceKitDialog>& dialog : m_traceKitDialogs) {
        const auto* firmware = dialog ? dialog->findChild<OtaDevicePanel*>() : nullptr;
        if (firmware != nullptr && firmware->installing()) return true;
    }
    return false;
}

bool MainWindow::confirmStopInstall(QWidget* parent) {
    return DialogPresenter::confirm(
        parent, tr("Firmware Upload"),
        tr("A firmware is being installed. Closing now stops it, and the device stays in its "
           "recovery until it receives a whole image."),
        tr("Stop and close"), tr("Keep installing"));
}

void MainWindow::onOtaTabCloseRequested(int index) {
    if (m_otaTab == nullptr || m_ribbon->pageAt(index) != m_otaTabPage) {
        return;
    }
    if (m_otaTab->uploading() && !confirmStopInstall(this)) {
        return;
    }
    removeRibbonTab(index);
    m_contentStack->removeWidget(m_otaTab);
    m_otaTab->deleteLater();
    m_otaTab = nullptr;
    m_otaTabPage = nullptr;
}

void MainWindow::onOpenBtpMonitor() {
    if (m_btpMonitorTab != nullptr) {
        for (int i = 0; i < m_ribbon->count(); ++i) {
            if (m_ribbon->pageAt(i) == m_btpMonitorTabPage) {
                m_ribbon->setCurrentIndex(i);
                break;
            }
        }
        return;
    }

    m_btpMonitorTab = new BtpMonitorTab(
        m_frameLog,
        [this](const QString& deviceId) -> QString {
            for (const Device& device : m_devicesGrid->devices()) {
                if (device.id == deviceId) {
                    return device.peerPassword;
                }
            }
            return QString();
        },
        this);
    m_contentStack->addWidget(m_btpMonitorTab);

    // An empty ribbon page: this tab carries no ribbon buttons of its own, the
    // page just gives it a slot in Ribbon's stack and a stable lookup key
    // (m_btpMonitorTabPage) -- same trick as m_openLogTabs/m_otaTabPage.
    auto* page = new QWidget(this);
    page->setObjectName("ribbonPage");
    page->setFixedHeight(kRibbonPageHeight);

    const int index = m_ribbon->addTab(tr("BTP Traffic"), page, /*enabled=*/true, QString(),
                                       /*closable=*/true);
    m_btpMonitorTabPage = page;
    m_ribbon->setCurrentIndex(index);
}

void MainWindow::onBtpMonitorTabCloseRequested(int index) {
    if (m_btpMonitorTab == nullptr || m_ribbon->pageAt(index) != m_btpMonitorTabPage) {
        return;
    }
    removeRibbonTab(index);
    m_contentStack->removeWidget(m_btpMonitorTab);
    m_btpMonitorTab->deleteLater();
    m_btpMonitorTab = nullptr;
    m_btpMonitorTabPage = nullptr;
}

void MainWindow::onOpenSettings() {
    if (!m_settingsWindow) {
        m_settingsWindow = new QDialog(this);
        m_settingsWindow->setWindowTitle(tr("Settings"));
        m_settingsWindow->setAttribute(Qt::WA_DeleteOnClose);
        m_settingsWindow->resize(900, 640);
        // SettingsPage keeps its own margins -- the window adds none, so it
        // looks exactly like it did as a tab.
        auto* layout = new QVBoxLayout(m_settingsWindow);
        layout->setContentsMargins(0, 0, 0, 0);
        m_settingsPage = new SettingsPage(m_settingsWindow);
        layout->addWidget(m_settingsPage);
        connect(m_settingsPage, &SettingsPage::clearRecentProjectsRequested, this,
                &MainWindow::onClearRecentFiles);
        connect(m_settingsPage, &SettingsPage::restartRequested, this,
                &MainWindow::restartApplication);
        connect(m_settingsPage, &SettingsPage::checkForUpdatesRequested, this,
                [this] { checkForUpdates(/*manual=*/true); });
        connect(m_settingsPage->buttonBox(), &QDialogButtonBox::rejected, m_settingsWindow,
                &QDialog::reject);
    }
    // Embedded, the Page top bar already reads "<- Settings" -- the page's
    // own big heading would just repeat it.
    m_settingsPage->setTitleVisible(!DialogPresenter::embedded());
    DialogPresenter::show(m_settingsWindow, DialogPresenter::Style::Page);
}

void MainWindow::onDeviceScriptRequested(const QString& deviceId) {
    DiagramScriptRuntime* runtime = m_scriptRuntimes.value(deviceId);
    if (runtime == nullptr) {
        return;
    }
    QString label = deviceId;
    QString currentScript;
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& device : devices) {
        if (device.id == deviceId) {
            label = device.name;
            currentScript = device.script;
            break;
        }
    }

    DiagramBlockConfigDialog dialog(label, currentScript, runtime, this);
    if (DialogPresenter::exec(dialog, DialogPresenter::Style::Page) != QDialog::Accepted) {
        // An OK that failed left the edited script in the engine.
        syncDeviceScript(deviceId);
        return;
    }
    // Read again: the device may have been edited, or removed, while the
    // editor was open.
    const QVector<Device> devicesNow = m_devicesGrid->devices();
    if (const Device* existing = findDevice(devicesNow, deviceId)) {
        Device updated = *existing;
        updated.script = dialog.script();
        m_devicesGrid->updateDevice(updated);
    }
}

void MainWindow::onDeviceToolsRequested(const QString& deviceId) {
    if (TraceKitDialog* open = m_traceKitDialogs.value(deviceId)) {
        open->raise();
        open->activateWindow();
        return;
    }
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& device : devices) {
        if (device.id != deviceId) {
            continue;
        }
        auto* dialog = new TraceKitDialog(
            device,
            [this, window = QPointer<MainWindow>(this), deviceId](const QString& line,
                                                                  TraceKitDialog::ResultFn done) {
                // A query failing as the app closes may ask again.
                if (!window) {
                    done(false, QString());
                    return;
                }
                DeviceConnection* target = m_deviceConnections.value(deviceId);
                if (target == nullptr || !target->isConnected()) {
                    done(false, tr("not connected"));
                    return;
                }
                target->backend()->runCommand(line, std::move(done));
            },
            this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);

        // Firmware: the OTA tab's flow for this one device, inside its panel.
        auto* firmware = new OtaDevicePanel(device, dialog);
        firmware->setKeyProvider([this](const QString& password) { return channelKeyFor(password); });
        connect(firmware, &OtaDevicePanel::recoveryRequested, this, [this](const QString& id) {
            if (DeviceConnection* target = m_deviceConnections.value(id)) {
                target->backend()->sendCommand(QByteArrayLiteral("btp -recovery"));
            }
        });
        connect(firmware, &OtaDevicePanel::statusMessage, this,
                [this](const QString& text) { postStatus(text, 8000); });
        auto pushDevice = [this, deviceId, dialog = QPointer<TraceKitDialog>(dialog),
                           firmware = QPointer<OtaDevicePanel>(firmware)]() {
            for (const Device& current : m_devicesGrid->devices()) {
                if (current.id != deviceId) continue;
                if (dialog) dialog->setDevice(current);
                if (firmware) firmware->setDevice(current);
            }
        };
        connect(m_devicesGrid, &DevicesGrid::deviceLiveStateChanged, dialog,
                [pushDevice, deviceId](const Device& changed) {
                    if (changed.id == deviceId) pushDevice();
                });
        connect(m_devicesGrid, &DevicesGrid::deviceReportedInfoChanged, dialog,
                [pushDevice, deviceId](const QString& id) {
                    if (id == deviceId) pushDevice();
                });
        dialog->addPage(firmware, tr("Firmware"), QStringLiteral("lucide:hard-drive-upload"));
        dialog->setCloseGuard(
            [this, firmware]() { return !firmware->installing() || confirmStopInstall(firmware); });

        m_traceKitDialogs.insert(deviceId, dialog);
        connect(dialog, &QObject::destroyed, this,
                [this, deviceId]() { m_traceKitDialogs.remove(deviceId); });
        DeviceConnection* connection = m_deviceConnections.value(deviceId);
        dialog->setConnected(connection != nullptr && connection->isConnected());
        // Through the presenter like every other dialog: on a phone (or a
        // compact preview) it opens inside the app instead of as a stray
        // top-level window.
        DialogPresenter::show(dialog, DialogPresenter::Style::Page);
        return;
    }
}

void MainWindow::refreshOtaTabDevices() {
    if (m_otaTab != nullptr) {
        m_otaTab->setDevices(m_devicesGrid->devices());
    }
}

}  // namespace traceview
