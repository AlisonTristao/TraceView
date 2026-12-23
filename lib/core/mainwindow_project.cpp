// MainWindow, new/open/save project, unsaved-changes tracking, gallery, recent files.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QJsonDocument>
#include <QFileDialog>
#include <QJsonArray>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "agentapptools.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "devices/devicesgrid.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationhistorywindow.h"
#include "diagnostics/notificationlog.h"
#include "dashboardgallerydialog.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"
#include "project/projectstore.h"
#include "project/workspacemanager.h"
#include "protocol/manifeststore.h"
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
#include "workspacestrip.h"
#include "notificationlistview.h"
#include "notificationtoasts.h"

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::onNewProject() {
    if (!confirmDiscardChanges(tr("New Project"))) {
        return;
    }
    startNewProject();
}

QByteArray MainWindow::projectSnapshot() {
    syncProjectSections();
    const ProjectStore& store = ProjectStore::instance();
    // Left out: what the app changes on its own without the user editing
    // anything -- which workspace is showing and the breakpoint picked from
    // the window size.
    QJsonObject workspaces = store.section("workspaces");
    workspaces.remove(QLatin1String("activeId"));
    QJsonArray list = workspaces.value(QLatin1String("list")).toArray();
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject entry = list.at(i).toObject();
        QJsonObject dashboard = entry.value(QLatin1String("dashboard")).toObject();
        dashboard.remove(QLatin1String("breakpoint"));
        entry[QLatin1String("dashboard")] = dashboard;
        list[i] = entry;
    }
    workspaces[QLatin1String("list")] = list;
    return QJsonDocument(
               QJsonObject{{"workspaces", workspaces}, {"devices", store.section("devices")}})
        .toJson(QJsonDocument::Compact);
}

MainWindow::KeepCleanGuard::KeepCleanGuard(MainWindow* window)
    : m_window(window),
      m_wasClean(!window->m_savedProjectSnapshot.isEmpty() && !window->hasUnsavedChanges()) {}

MainWindow::KeepCleanGuard::~KeepCleanGuard() {
    if (m_wasClean) {
        m_window->markProjectClean();
    }
}

void MainWindow::markProjectClean() {
    m_savedProjectSnapshot = projectSnapshot();
}

bool MainWindow::hasUnsavedChanges() {
    return projectSnapshot() != m_savedProjectSnapshot;
}

bool MainWindow::confirmDiscardChanges(const QString& title) {
    if (!hasUnsavedChanges()) {
        return true;
    }
    const auto answer = DialogPresenter::question(
        this, title, tr("The current project has unsaved changes. Save them first?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Discard) {
        return true;
    }
    if (answer != QMessageBox::Save) {
        return false;
    }
    onSaveProject();
    // Save As cancelled, or the write failed: keep the project open.
    return !hasUnsavedChanges();
}

void MainWindow::startNewProject() {
    delete m_scriptQuestion;
    ProjectStore::instance().reset();
    WorkspaceManager::instance().reset();
    applyWorkspaceAppearance();  // a fresh workspace follows the app-wide look
    loadDashboardJson(QJsonObject(), DashboardLoadBreakpoint::DeviceDefault);
    m_dashboardGrid->undoStack()->clear();
    m_devicesGrid->fromJson(QJsonObject());
    m_devicesGrid->undoStack()->clear();
    refreshPropertiesPanel();
    refreshLayersPanel();
    refreshWorkspaceStrip();
    markProjectClean();
    postStatus(tr("Started a new project."), 3000);
}

void MainWindow::syncProjectSections() {
    WorkspaceManager::instance().setDashboardFor(WorkspaceManager::instance().activeId(),
                                                 m_dashboardGrid->toJson());
    ProjectStore::instance().setSection("workspaces", WorkspaceManager::instance().toJson());
    ProjectStore::instance().setSection("devices", m_devicesGrid->toJson());
}

void MainWindow::onSaveProject() {
    const QString path = ProjectStore::instance().currentPath();
    // The built-in example is compiled in and can't be written -- saving it
    // means keeping a copy in the gallery instead.
    if (DashboardGallery::isBuiltInExample(path)) {
        onAddToGallery();
        return;
    }

    syncProjectSections();
    // A newer version's file is not replaced by a plain Save.
    if (path.isEmpty() || ProjectStore::instance().isFromNewerVersion()) {
        onSaveProjectAs();
        return;
    }

    if (!ProjectStore::instance().save()) {
        DialogPresenter::warning(this, tr("Save Project"), ProjectStore::instance().lastError());
        return;
    }
    markProjectClean();
    addRecentFile(path);
}

void MainWindow::onSaveProjectAs() {
    syncProjectSections();

    const QString path =
        QFileDialog::getSaveFileName(this, tr("Save Project As"), QString(), kProjectFileFilter);
    if (path.isEmpty()) {
        return;
    }

    if (!ProjectStore::instance().saveAs(path)) {
        DialogPresenter::warning(this, tr("Save Project"), ProjectStore::instance().lastError());
        return;
    }
    markProjectClean();
    addRecentFile(path);
}

void MainWindow::onOpenProject() {
    const QString path =
        QFileDialog::getOpenFileName(this, tr("Open Project"), QString(), kProjectFileFilter);
    if (path.isEmpty()) {
        return;
    }
    openRecentFile(path);
}

void MainWindow::onAddToGallery() {
    // Suggest the entry already open, so re-adding it reads as an update.
    const QString current = DashboardGallery::nameForPath(ProjectStore::instance().currentPath());
    bool ok = false;
    const QString name =
        DialogPresenter::getText(this, tr("Add to Gallery"), tr("Dashboard name:"),
                                 QLineEdit::Normal, current, &ok)
            .trimmed();
    if (!ok) {
        return;
    }
    QString error;
    if (!DashboardGallery::isValidName(name, &error)) {
        DialogPresenter::warning(this, tr("Add to Gallery"), error);
        return;
    }
    if ((name != current || ProjectStore::instance().isFromNewerVersion()) &&
        DashboardGallery::contains(name) &&
        DialogPresenter::question(
            this, tr("Add to Gallery"),
            tr("The gallery already has a dashboard named \"%1\". Replace it?").arg(name)) !=
            QMessageBox::Yes) {
        return;
    }

    syncProjectSections();
    if (!ProjectStore::instance().saveAs(DashboardGallery::pathFor(name))) {
        DialogPresenter::warning(this, tr("Add to Gallery"), ProjectStore::instance().lastError());
        return;
    }
    markProjectClean();

    // The first entry ever added takes over from the built-in example
    // straight away; after that, changing the default is an explicit choice.
    if (!DashboardGallery::contains(DashboardGallery::defaultName())) {
        DashboardGallery::setDefaultName(name);
        postStatus(tr("Added \"%1\" to the gallery -- it now opens at startup.").arg(name), 5000);
    } else if (DashboardGallery::defaultName() != name &&
               DialogPresenter::confirm(
                   this, tr("Add to Gallery"),
                   tr("Open \"%1\" every time TraceView starts, instead of \"%2\"?")
                       .arg(name, DashboardGallery::defaultName()),
                   tr("Set as Default"), tr("Not Now"))) {
        DashboardGallery::setDefaultName(name);
        postStatus(tr("\"%1\" now opens at startup.").arg(name), 5000);
    } else {
        postStatus(tr("Saved \"%1\" to the gallery.").arg(name), 3000);
    }
}

void MainWindow::onOpenGallery() {
    DashboardGalleryDialog dialog(this);
    QString toOpen;
    connect(&dialog, &DashboardGalleryDialog::openRequested, this,
            [&toOpen](const QString& path) { toOpen = path; });
    DialogPresenter::exec(dialog, DialogPresenter::Style::Page);
    // Opened only after the dialog is gone, so its own teardown doesn't
    // race the dashboard rebuild.
    if (!toOpen.isEmpty()) {
        openRecentFile(toOpen);
    }
}

void MainWindow::openRecentFile(const QString& path) {
    // Every user-facing open (Open..., recent list, gallery) lands here; the
    // agent tools call loadProjectFile() directly and never prompt.
    if (!confirmDiscardChanges(tr("Open Project"))) {
        return;
    }
    if (!loadProjectFile(path)) {
        DialogPresenter::warning(this, tr("Open Project"), ProjectStore::instance().lastError());
        return;
    }
    addRecentFile(path);
    if (ProjectStore::instance().isFromNewerVersion()) {
        DialogPresenter::warning(this, tr("Open Project"), newerProjectWarning());
    }
}

QString MainWindow::newerProjectWarning() {
    return tr("This project was saved by a newer version of TraceView. Parts of it may be "
              "missing here, so Save asks for a new file instead of replacing this one.");
}

bool MainWindow::loadProjectFile(const QString& path) {
    if (!ProjectStore::instance().load(path)) {
        return false;
    }

    const QJsonObject workspacesSection = ProjectStore::instance().section("workspaces");
    if (workspacesSection.isEmpty()) {
        // Older project file, predating workspaces -- migrate its single
        // "dashboard" section into a lone Default workspace.
        WorkspaceManager::instance().reset();
        WorkspaceManager::instance().setDashboardFor(WorkspaceManager::instance().activeId(),
                                                     ProjectStore::instance().section("dashboard"));
    } else {
        WorkspaceManager::instance().fromJson(workspacesSection);
    }

    delete m_scriptQuestion;  // about the project that was open

    // Devices first: a widget resolves its device when created and never
    // retries. Old projects have no devices section; fromJson() of an empty
    // object clears the list.
    m_loadingProject = true;
    m_devicesGrid->fromJson(ProjectStore::instance().section("devices"));
    m_loadingProject = false;
    m_devicesGrid->undoStack()->clear();
    // Before the widgets are built, so they come up in the workspace's own
    // appearance (if it pinned one) instead of repainting right after.
    applyWorkspaceAppearance();
    loadDashboardJson(
        WorkspaceManager::instance().dashboardFor(WorkspaceManager::instance().activeId()),
        DashboardLoadBreakpoint::DeviceDefault);
    m_dashboardGrid->undoStack()->clear();
    // The active workspace was resolved as it loaded; this covers the
    // others' saved JSON (names filled in from the manifest cache).
    resolveDashboardBindings();
    refreshPropertiesPanel();
    refreshLayersPanel();
    refreshWorkspaceStrip();
    markProjectClean();
    // Later, so it never holds up the load -- nor asks when an assistant
    // allowed to do everything opened the project (its tool has started the
    // scripts by then).
    QTimer::singleShot(0, this, &MainWindow::askAboutHeldScripts);
    return true;
}

QStringList MainWindow::recentProjectFiles() {
    return QSettings().value(kRecentFilesSettingsKey).toStringList();
}

void MainWindow::addRecentFile(const QString& path) {
    // Gallery entries (and the built-in example) have their own window --
    // Open Recent stays about files the developer picked on disk.
    if (DashboardGallery::isBuiltInExample(path) ||
        !DashboardGallery::nameForPath(path).isEmpty()) {
        return;
    }
    QSettings settings;
    QStringList files = settings.value(kRecentFilesSettingsKey).toStringList();
    files.removeAll(path);
    files.prepend(path);
    while (files.size() > AppSettings::instance().recentProjectsLimit()) {
        files.removeLast();
    }
    settings.setValue(kRecentFilesSettingsKey, files);
    updateRecentFilesMenu();
}

}  // namespace traceview
