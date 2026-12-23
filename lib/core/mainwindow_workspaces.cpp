// MainWindow, workspace strip and workspace create/rename/switch/delete, dashboard JSON load.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QStringList>
#include <QVBoxLayout>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "appnavbar.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "devices/devicesgrid.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "homepage.h"
#include "nearbyrobots.h"
#include "project/workspacemanager.h"
#include "protocol/manifeststore.h"
#include "ribbon.h"
#include "theme/dialogpresenter.h"
#include "theme/iconlibrary.h"
#include "traceview/thememanager.h"
#include "traceview/version.h"
#include "iconpickerdialog.h"
#include "workspacestrip.h"
#include "notificationtoasts.h"

#include "notificationbell.h"
#include <QScrollArea>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::loadDashboardJson(const QJsonObject& json, DashboardLoadBreakpoint policy) {
    // The JSON's "breakpoint" is whatever a developer last had selected, so
    // it is ignored: a new project opens on this screen's breakpoint, a
    // workspace switch keeps the current one. Written into the JSON before
    // fromJson(), which would otherwise flash the stored breakpoint first.
    const DashboardBreakpoint current = m_dashboardGrid->currentBreakpoint();
    DashboardBreakpoint target = policy == DashboardLoadBreakpoint::DeviceDefault
                                     ? detectBreakpoint(current, 0)
                                     : current;
    if (policy == DashboardLoadBreakpoint::DeviceDefault) {
        // Hidden canvas: detectBreakpoint() kept `current`; measure for real
        // once the Dashboard is shown (applyPendingDeviceBreakpoint()).
        m_deviceBreakpointPending = !m_dashboardScrollArea->isVisible();
    }
    if (UserModeManager::instance().mode() == UserModeManager::UserMode::User) {
        target = detectBreakpoint(target, kBreakpointHysteresisPx);
    }
    QJsonObject withBreakpoint = json;
    withBreakpoint["breakpoint"] = breakpointToString(target);
    // Every caller has already made the incoming workspace the active one,
    // so the outgoing one is now "in the background": subscribe it before
    // its widgets go, prune (and re-derive retention) once the new ones
    // exist -- see syncBackgroundTelemetry().
    syncBackgroundTelemetry(BackgroundSync::AddOnly);
    m_dashboardGrid->fromJson(withBreakpoint);
    syncBackgroundTelemetry(BackgroundSync::Full);
}

void MainWindow::buildWorkspaceStrip() {
    const ThemePalette& palette = ThemeManager::instance().currentTheme();

    // Between the ribbon and the content area, so it sits right above the
    // canvas; shown only on the Dashboard tab (updateNavigationChrome()) and
    // kept in fullscreen, which hides the ribbon's tab row but not this.
    m_workspaceStrip = new WorkspaceStrip(m_appShell);
    connect(m_workspaceStrip, &WorkspaceStrip::workspaceSelected, this,
            &MainWindow::onWorkspaceSelected);
    connect(m_workspaceStrip, &WorkspaceStrip::workspaceDeleteRequested, this,
            &MainWindow::onWorkspaceDeleteRequested);
    connect(m_workspaceStrip, &WorkspaceStrip::newWorkspaceRequested, this,
            &MainWindow::onNewWorkspaceRequested);
    connect(m_workspaceStrip, &WorkspaceStrip::iconChangeRequested, this,
            &MainWindow::pickWorkspaceIcon);
    connect(m_workspaceStrip, &WorkspaceStrip::renameRequested, this,
            &MainWindow::renameWorkspace);
    m_workspaceStrip->updateIcons(palette.textPrimary, palette.accent);
    static_cast<QVBoxLayout*>(m_appShell->layout())
        ->insertWidget(m_appShell->layout()->indexOf(m_contentRow), m_workspaceStrip);

    // The very bottom of m_appShell, under m_statusRow; exactly one of the
    // two is visible at a time (updateChromeVisibility()).
    m_appNavBar = new AppNavBar(m_appShell);
    connect(m_appNavBar, &AppNavBar::homeRequested, this, &MainWindow::showHomeTab);
    connect(m_appNavBar, &AppNavBar::dashboardRequested, this, &MainWindow::showDashboardTab);
    connect(m_appNavBar, &AppNavBar::robotsRequested, this, [this]() {
        m_ribbon->setCurrentIndex(m_devicesTabIndex);
        onRibbonTabChanged(m_devicesTabIndex);
    });
    // The same panel the bell opens (a Page in compact chrome); the bell
    // itself is hidden there, so this item stands in for it.
    connect(m_appNavBar, &AppNavBar::notificationsRequested, this, [this]() {
        if (m_notificationBell) {
            m_notificationBell->click();
        }
    });
    m_appNavBar->setDeveloperMode(developerUiActive());
    m_appNavBar->setVisible(compactChromeActive());
    m_appShell->layout()->addWidget(m_appNavBar);
    updateNavigationChrome(m_ribbon->currentIndex());

    refreshWorkspaceStrip();
}

void MainWindow::refreshWorkspaceStrip() {
    QVector<WorkspaceStrip::Entry> entries;
    for (const Workspace& workspace : WorkspaceManager::instance().workspaces()) {
        entries.append({workspace.id, workspace.name, false, resolvedWorkspaceIcon(workspace.icon)});
    }
    entries.append({QString::fromLatin1(kSubscriptionsWorkspaceId), tr("Subscriptions"), true,
                    QString::fromLatin1(kSubscriptionsWorkspaceIconId)});
    const QString activeId = m_subscriptionsWorkspaceActive
                                 ? QString::fromLatin1(kSubscriptionsWorkspaceId)
                                 : WorkspaceManager::instance().activeId();
    m_workspaceStrip->setWorkspaces(entries, activeId);
}

bool MainWindow::pickWorkspaceIcon(const QString& id) {
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    if (workspaces.nameFor(id).isEmpty()) {
        return false;  // built-in (Subscriptions) or already deleted
    }
    IconPickerDialog dialog(resolvedWorkspaceIcon(workspaces.iconFor(id)), this);
    if (DialogPresenter::exec(dialog, DialogPresenter::Style::Page) != QDialog::Accepted) {
        return false;
    }
    workspaces.setIconFor(id, dialog.selectedId());
    refreshWorkspaceStrip();
    return true;
}

void MainWindow::renameWorkspace(const QString& id) {
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QString oldName = workspaces.nameFor(id);
    if (oldName.isEmpty()) {
        return;  // built-in (Subscriptions) or already deleted
    }
    bool ok = false;
    const QString name = DialogPresenter::getText(this, tr("Rename Workspace"), tr("Name:"),
                                                  QLineEdit::Normal, oldName, &ok);
    if (!ok || name.trimmed().isEmpty() || name.trimmed() == oldName) {
        return;
    }
    const QString stored = workspaces.renameWorkspace(id, name);
    refreshWorkspaceStrip();
    postStatus(tr("Renamed workspace \"%1\" to \"%2\".").arg(oldName, stored), 3000,
               StatusSeverity::Success);
}

void MainWindow::switchToWorkspace(const QString& id) {
    // Showing a workspace may renormalize its stored JSON (an older layout
    // rebuilt by the current grid); that alone must not count as unsaved.
    const KeepCleanGuard keepClean(this);
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    m_subscriptionsWorkspaceActive = id == QLatin1String(kSubscriptionsWorkspaceId);
    m_ribbon->setCurrentIndex(m_dashboardTabIndex);
    onRibbonTabChanged(m_dashboardTabIndex);
    refreshWorkspaceStrip();
    if (m_subscriptionsWorkspaceActive) {
        // No look of its own: it keeps the one of the workspace behind it.
        // Applying the app-wide look here wiped a pinned workspace's look,
        // and coming back to that same workspace (the early return below)
        // never put it back.
        updateSubscriptionsWorkspace();
        return;
    }
    if (id == workspaces.activeId()) {
        return;
    }

    workspaces.setDashboardFor(workspaces.activeId(), m_dashboardGrid->toJson());
    workspaces.setActiveId(id);
    applyWorkspaceAppearance();
    loadDashboardJson(workspaces.dashboardFor(id));
    m_dashboardGrid->undoStack()->clear();
    refreshPropertiesPanel();
    refreshLayersPanel();
    refreshWorkspaceStrip();
}

void MainWindow::cycleWorkspace(int direction) {
    QStringList ids;
    for (const auto& workspace : WorkspaceManager::instance().workspaces()) {
        ids.append(workspace.id);
    }
    ids.append(QString::fromLatin1(kSubscriptionsWorkspaceId));
    const QString activeId = m_subscriptionsWorkspaceActive
                                 ? QString::fromLatin1(kSubscriptionsWorkspaceId)
                                 : WorkspaceManager::instance().activeId();
    const int index = qMax(0, int(ids.indexOf(activeId)));
    switchToWorkspace(ids[(index + direction + ids.size()) % ids.size()]);
}

void MainWindow::onWorkspaceSelected(const QString& id) {
    switchToWorkspace(id);
}

void MainWindow::onNewWorkspaceRequested() {
    bool ok = false;
    const QString name = DialogPresenter::getText(this, tr("New Workspace"), tr("Name:"),
                                                  QLineEdit::Normal, tr("Workspace"), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    const QString newId = createWorkspace(name.trimmed());
    // Straight on to its icon -- the icon is what the chip shows
    // beside the name. Cancelling keeps the default glyph; it can be changed later.
    pickWorkspaceIcon(newId);
    postStatus(tr("Created workspace \"%1\".").arg(WorkspaceManager::instance().nameFor(newId)),
               3000, StatusSeverity::Success);
}

QString MainWindow::createWorkspace(const QString& name) {
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    workspaces.setDashboardFor(workspaces.activeId(), m_dashboardGrid->toJson());
    const QString newId = workspaces.createWorkspace(name);
    m_subscriptionsWorkspaceActive = false;
    m_ribbon->setCurrentIndex(m_dashboardTabIndex);
    onRibbonTabChanged(m_dashboardTabIndex);
    applyWorkspaceAppearance();  // not the look the previous one may have pinned
    loadDashboardJson(QJsonObject());
    m_dashboardGrid->undoStack()->clear();
    refreshPropertiesPanel();
    refreshLayersPanel();
    refreshWorkspaceStrip();
    return newId;
}

void MainWindow::onWorkspaceDeleteRequested(const QString& id) {
    if (id == QLatin1String(kSubscriptionsWorkspaceId)) {
        return;
    }
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    if (workspaces.workspaces().size() <= 1) {
        return;
    }

    const QString name = workspaces.nameFor(id);
    if (DialogPresenter::question(
            this, tr("Delete Workspace"),
            tr("Delete workspace \"%1\"? This cannot be undone.").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    deleteWorkspace(id);
}

void MainWindow::deleteWorkspace(const QString& id) {
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QString name = workspaces.nameFor(id);
    if (name.isEmpty() || workspaces.workspaces().size() <= 1) {
        return;
    }
    const bool wasActive = id == workspaces.activeId();
    workspaces.removeWorkspace(id);
    if (wasActive) {
        applyWorkspaceAppearance();
        loadDashboardJson(workspaces.dashboardFor(workspaces.activeId()));
        m_dashboardGrid->undoStack()->clear();
        refreshPropertiesPanel();
        refreshLayersPanel();
    } else {
        syncBackgroundTelemetry(BackgroundSync::Full);
    }
    refreshWorkspaceStrip();
    postStatus(tr("Deleted workspace \"%1\".").arg(name), 3000);
}

}  // namespace traceview
