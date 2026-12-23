// AgentAppTools, MCP project and gallery tools.
// One of the agentapptools*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "agentapptools.h"

#include "core/agentapptools.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <cmath>
#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"
#include "project/projectstore.h"
#include "theme/dialogpresenter.h"

#include "agentapptools_p.h"

namespace traceview {

using namespace agentapptools_detail;

void AgentAppTools::registerProjectTools(MainWindow* window, ToolRegistry* registry) {
    AgentTool list;
    list.name = "list_projects";
    list.title = "List projects";
    list.readOnly = true;
    list.description =
        "The open project's file, File > Open Recent's list, and the dashboard gallery "
        "(projects kept inside TraceView; the default one opens at startup).";
    list.handler = [](const QJsonObject&, const AgentToolReply& reply) {
        const QString path = ProjectStore::instance().currentPath();
        // Name -> Lucide id, for the entries that have one (their own, else
        // their first workspace's).
        QJsonObject galleryIcons;
        for (const QString& name : DashboardGallery::names()) {
            const QString icon = DashboardGallery::info(name).icon;
            if (!icon.isEmpty()) {
                galleryIcons[name] = icon;
            }
        }
        reply(AgentToolResult::json(QJsonObject{
            {"current", DashboardGallery::isBuiltInExample(path)
                            ? QStringLiteral("(built-in example)")
                            : path},
            {"currentGalleryName", DashboardGallery::nameForPath(path)},
            {"recent", QJsonArray::fromStringList(MainWindow::recentProjectFiles())},
            {"gallery", QJsonArray::fromStringList(DashboardGallery::names())},
            {"galleryIcons", galleryIcons},
            {"galleryDefault", DashboardGallery::defaultName()},
        }));
    };
    registry->registerTool(list);

    AgentTool create;
    create.name = "new_project";
    create.title = "New project";
    create.destructive = true;
    create.description =
        "Starts a new, empty project (no devices, one empty workspace) after the user confirms; "
        "unsaved changes to the open one are lost, so save_project first if they matter.";
    create.handler = [window](const QJsonObject&, const AgentToolReply& reply) {
        if (!confirm(window, QCoreApplication::translate("AgentAppTools", "New Project"),
                     QCoreApplication::translate(
                         "AgentAppTools",
                         "An AI assistant wants to start a new, empty project. Unsaved changes "
                         "to the current one will be lost."))) {
            reply(AgentToolResult::error(QStringLiteral("The user declined.")));
            return;
        }
        window->startNewProject();
        reply(AgentToolResult::text(QStringLiteral("Started a new project.")));
    };
    registry->registerTool(create);

    const auto openPath = [window](const QString& path, const QString& label,
                                   const AgentToolReply& reply) {
        if (!confirm(window, QCoreApplication::translate("AgentAppTools", "Open Project"),
                     QCoreApplication::translate(
                         "AgentAppTools",
                         "An AI assistant wants to open \"%1\". Unsaved changes to the current "
                         "project will be lost.")
                         .arg(label))) {
            reply(AgentToolResult::error(QStringLiteral("The user declined.")));
            return;
        }
        if (!window->loadProjectFile(path)) {
            reply(AgentToolResult::error(ProjectStore::instance().lastError()));
            return;
        }
        window->addRecentFile(path);
        if (AppSettings::instance().agentAutoApprove()) {
            QStringList scripts;
            for (const Device& device : window->heldScriptDevices()) {
                scripts.append(device.script);
            }
            window->runHeldScripts(scripts, /*remember=*/false);
        }
        QStringList off;
        for (const Device& device : window->heldScriptDevices()) {
            off.append(device.name.isEmpty() ? device.id : device.name);
        }
        QString text = QStringLiteral("Opened %1.").arg(label);
        if (!off.isEmpty()) {
            text += QStringLiteral(
                        " The scripts of these devices stay off until the user accepts them in "
                        "TraceView: %1.")
                        .arg(off.join(QStringLiteral(", ")));
        }
        if (ProjectStore::instance().isFromNewerVersion()) {
            text += QStringLiteral(
                " It was saved by a newer TraceView, so parts of it may be missing here: to save "
                "it, pass save_project a path (another file keeps the original whole).");
        }
        reply(AgentToolResult::text(text));
    };

    AgentTool open;
    open.name = "open_project";
    open.title = "Open project";
    open.description =
        "Opens a .tvproj file after the user confirms (unsaved changes to the open project are "
        "lost). Paths of recent projects come from list_projects. Device scripts the project "
        "brings stay off until the user accepts them, unless everything is allowed without "
        "asking.";
    open.inputSchema = AgentSchema().string("path", "Absolute path of the .tvproj.", true).toJson();
    open.handler = [openPath](const QJsonObject& args, const AgentToolReply& reply) {
        const QString path = args.value("path").toString();
        if (!QFileInfo(path).isFile()) {
            reply(AgentToolResult::error(QStringLiteral("No file at %1.").arg(path)));
            return;
        }
        openPath(path, QDir::toNativeSeparators(path), reply);
    };
    registry->registerTool(open);

    AgentTool openGallery;
    openGallery.name = "open_gallery_dashboard";
    openGallery.title = "Open gallery dashboard";
    openGallery.description =
        "Opens a project from the dashboard gallery by name (list_projects) after the user "
        "confirms. An empty name opens the built-in example.";
    openGallery.inputSchema = AgentSchema().string("name", "Gallery name.", true).toJson();
    openGallery.handler = [openPath](const QJsonObject& args, const AgentToolReply& reply) {
        const QString name = args.value("name").toString();
        if (name.isEmpty()) {
            openPath(DashboardGallery::kBuiltInExamplePath, QStringLiteral("the built-in example"),
                     reply);
            return;
        }
        if (!DashboardGallery::contains(name)) {
            reply(AgentToolResult::error(QStringLiteral("The gallery has no \"%1\".").arg(name)));
            return;
        }
        openPath(DashboardGallery::pathFor(name), name, reply);
    };
    registry->registerTool(openGallery);

    AgentTool addGallery;
    addGallery.name = "save_to_gallery";
    addGallery.title = "Save to gallery";
    addGallery.description =
        "Saves the open project into the dashboard gallery under a name (replacing an entry of "
        "that name asks the user first). makeDefault opens it at every startup; icon is the Lucide "
        "id (lucide:rocket) its gallery card shows.";
    addGallery.inputSchema = AgentSchema()
                                 .string("name", "Gallery name (must work as a file name).", true)
                                 .boolean("makeDefault", "Open it at startup.")
                                 .string("icon",
                                         "Lucide icon id for the gallery card, e.g. lucide:rocket.")
                                 .toJson();
    addGallery.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString name = args.value("name").toString().trimmed();
        QString error;
        if (!DashboardGallery::isValidName(name, &error)) {
            reply(AgentToolResult::error(error));
            return;
        }
        const QString current =
            DashboardGallery::nameForPath(ProjectStore::instance().currentPath());
        if (name != current && DashboardGallery::contains(name) &&
            !confirm(window, QCoreApplication::translate("AgentAppTools", "Add to Gallery"),
                     QCoreApplication::translate(
                         "AgentAppTools",
                         "An AI assistant wants to replace the gallery dashboard \"%1\".")
                         .arg(name))) {
            reply(AgentToolResult::error(QStringLiteral("The user declined.")));
            return;
        }
        window->syncProjectSections();
        if (!ProjectStore::instance().saveAs(DashboardGallery::pathFor(name))) {
            reply(AgentToolResult::error(ProjectStore::instance().lastError()));
            return;
        }
        window->markProjectClean();
        const QString icon = args.value("icon").toString().trimmed();
        if (!icon.isEmpty() && !DashboardGallery::setIcon(name, icon, &error)) {
            reply(AgentToolResult::error(
                QStringLiteral("Saved, but the icon wasn't set: %1").arg(error)));
            return;
        }
        if (args.value("makeDefault").toBool() ||
            !DashboardGallery::contains(DashboardGallery::defaultName())) {
            DashboardGallery::setDefaultName(name);
        }
        reply(AgentToolResult::json(
            QJsonObject{{"name", name}, {"default", DashboardGallery::defaultName() == name}}));
    };
    registry->registerTool(addGallery);

    AgentTool galleryDefault;
    galleryDefault.name = "set_gallery_default";
    galleryDefault.title = "Set gallery default";
    galleryDefault.description =
        "Chooses which gallery dashboard opens at startup; an empty name goes back to the "
        "built-in example.";
    galleryDefault.inputSchema = AgentSchema().string("name", "Gallery name.", true).toJson();
    galleryDefault.handler = [](const QJsonObject& args, const AgentToolReply& reply) {
        const QString name = args.value("name").toString();
        if (!name.isEmpty() && !DashboardGallery::contains(name)) {
            reply(AgentToolResult::error(QStringLiteral("The gallery has no \"%1\".").arg(name)));
            return;
        }
        DashboardGallery::setDefaultName(name);
        reply(AgentToolResult::text(QStringLiteral("Done.")));
    };
    registry->registerTool(galleryDefault);

    AgentTool removeGallery;
    removeGallery.name = "delete_gallery_dashboard";
    removeGallery.title = "Delete gallery dashboard";
    removeGallery.destructive = true;
    removeGallery.description =
        "Deletes a dashboard from the gallery after the user confirms; this can't be undone.";
    removeGallery.inputSchema = AgentSchema().string("name", "Gallery name.", true).toJson();
    removeGallery.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString name = args.value("name").toString();
        if (!DashboardGallery::contains(name)) {
            reply(AgentToolResult::error(QStringLiteral("The gallery has no \"%1\".").arg(name)));
            return;
        }
        if (!confirm(window, QCoreApplication::translate("AgentAppTools", "Delete Dashboard"),
                     QCoreApplication::translate(
                         "AgentAppTools",
                         "An AI assistant wants to delete the gallery dashboard \"%1\". This "
                         "cannot be undone.")
                         .arg(name))) {
            reply(AgentToolResult::error(QStringLiteral("The user declined.")));
            return;
        }
        QString error;
        if (!DashboardGallery::remove(name, &error)) {
            reply(AgentToolResult::error(error));
            return;
        }
        reply(AgentToolResult::text(QStringLiteral("Deleted \"%1\".").arg(name)));
    };
    registry->registerTool(removeGallery);

    AgentTool renameGallery;
    renameGallery.name = "rename_gallery_dashboard";
    renameGallery.title = "Rename gallery dashboard";
    renameGallery.description =
        "Renames a dashboard in the gallery (the built-in example can't be renamed). The "
        "gallery's default follows the rename, and a project open from that entry keeps "
        "saving to it.";
    renameGallery.inputSchema = AgentSchema()
                                    .string("name", "Current gallery name.", true)
                                    .string("newName", "New name.", true)
                                    .toJson();
    renameGallery.handler = [](const QJsonObject& args, const AgentToolReply& reply) {
        const QString oldName = args.value("name").toString();
        const QString newName = args.value("newName").toString().trimmed();
        if (!DashboardGallery::contains(oldName)) {
            reply(
                AgentToolResult::error(QStringLiteral("The gallery has no \"%1\".").arg(oldName)));
            return;
        }
        if (newName == oldName) {
            reply(AgentToolResult::text(QStringLiteral("Nothing to rename.")));
            return;
        }
        const QString oldPath = DashboardGallery::pathFor(oldName);
        QString error;
        if (!DashboardGallery::rename(oldName, newName, &error)) {
            reply(AgentToolResult::error(error));
            return;
        }
        // As the gallery dialog does: Save keeps writing to the renamed file.
        if (ProjectStore::instance().currentPath() == oldPath) {
            ProjectStore::instance().setCurrentPath(DashboardGallery::pathFor(newName));
        }
        reply(AgentToolResult::text(
            QStringLiteral("Renamed \"%1\" to \"%2\".").arg(oldName, newName)));
    };
    registry->registerTool(renameGallery);

    AgentTool exportGallery;
    exportGallery.name = "export_gallery_dashboard";
    exportGallery.title = "Export gallery dashboard";
    exportGallery.description =
        "Copies a gallery dashboard out as a .tvproj file (the gallery's Export). An empty name "
        "exports the built-in example. Overwriting an existing file asks the user first.";
    exportGallery.inputSchema =
        AgentSchema()
            .string("name", "Gallery name; empty for the built-in example.")
            .string("path", "Absolute path of the .tvproj file to write.", true)
            .toJson();
    exportGallery.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        const QString name = args.value("name").toString();
        QString target = args.value("path").toString();
        if (!name.isEmpty() && !DashboardGallery::contains(name)) {
            reply(AgentToolResult::error(QStringLiteral("The gallery has no \"%1\".").arg(name)));
            return;
        }
        if (target.isEmpty() || QFileInfo(target).isRelative()) {
            reply(AgentToolResult::error(QStringLiteral("path must be absolute.")));
            return;
        }
        if (!target.endsWith(QLatin1String(".tvproj"), Qt::CaseInsensitive)) {
            target += QLatin1String(".tvproj");
        }
        const QString source =
            name.isEmpty() ? DashboardGallery::kBuiltInExamplePath : DashboardGallery::pathFor(name);
        if (QFileInfo::exists(target)) {
            if (!confirm(window, QCoreApplication::translate("AgentAppTools", "Export Dashboard"),
                         QCoreApplication::translate(
                             "AgentAppTools",
                             "An AI assistant wants to overwrite \"%1\" with a gallery "
                             "dashboard.")
                             .arg(QDir::toNativeSeparators(target)))) {
                reply(AgentToolResult::error(QStringLiteral("The user declined.")));
                return;
            }
            QFile::remove(target);  // QFile::copy() never overwrites
        }
        if (!QFile::copy(source, target)) {
            reply(AgentToolResult::error(QStringLiteral("Couldn't write \"%1\".").arg(target)));
            return;
        }
        // A copy out of the Qt resource system comes out read-only.
        QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner |
                                          QFileDevice::WriteUser);
        reply(AgentToolResult::text(QStringLiteral("Wrote %1.").arg(target)));
    };
    registry->registerTool(exportGallery);

    AgentTool clearRecent;
    clearRecent.name = "clear_recent_projects";
    clearRecent.title = "Clear recent projects";
    clearRecent.description =
        "Empties File > Open Recent (the files themselves stay where they are).";
    clearRecent.inputSchema = AgentSchema().toJson();
    clearRecent.handler = [window](const QJsonObject&, const AgentToolReply& reply) {
        window->onClearRecentFiles();
        reply(AgentToolResult::text(QStringLiteral("Recent projects cleared.")));
    };
    registry->registerTool(clearRecent);

    AgentTool save;
    save.name = "save_project";
    save.title = "Save project";
    save.description =
        "Writes the project (devices and every workspace) to its .tvproj file. Without a path "
        "it saves over the open file; a project that has none yet, or one written by a newer "
        "TraceView, needs an absolute path. Overwriting another file asks the user first.";
    save.inputSchema =
        AgentSchema().string("path", "Absolute path of the .tvproj file to write.").toJson();
    save.handler = [window](const QJsonObject& args, const AgentToolReply& reply) {
        ProjectStore& store = ProjectStore::instance();
        QString path = args.value("path").toString();
        if (path.isEmpty()) {
            path = store.currentPath();
            if (path.isEmpty() || DashboardGallery::isBuiltInExample(path)) {
                reply(AgentToolResult::error(
                    QStringLiteral("This project has no file yet: pass an absolute path.")));
                return;
            }
            if (store.isFromNewerVersion()) {
                reply(AgentToolResult::error(QStringLiteral(
                    "Not saved: the open file was written by a newer TraceView, and saving over "
                    "it would drop what this version does not know. Pass an absolute path: "
                    "another file, or the same one to replace it.")));
                return;
            }
        } else if (!QDir::isAbsolutePath(path)) {
            reply(AgentToolResult::error(QStringLiteral("The path must be absolute.")));
            return;
        }
        if (!path.endsWith(QLatin1String(".tvproj"), Qt::CaseInsensitive)) {
            path += QLatin1String(".tvproj");
        }
        if (QFileInfo::exists(path) && QFileInfo(path) != QFileInfo(store.currentPath()) &&
            !confirm(window, QCoreApplication::translate("AgentAppTools", "Save Project"),
                     QCoreApplication::translate(
                         "AgentAppTools",
                         "An AI assistant wants to overwrite \"%1\" with the open project.")
                         .arg(QDir::toNativeSeparators(path)))) {
            reply(AgentToolResult::error(QStringLiteral("The user declined.")));
            return;
        }
        window->syncProjectSections();
        const bool ok = path == store.currentPath() ? store.save() : store.saveAs(path);
        if (!ok) {
            reply(AgentToolResult::error(store.lastError()));
            return;
        }
        window->markProjectClean();
        window->addRecentFile(path);
        window->postStatus(
            QCoreApplication::translate("AgentAppTools", "An AI assistant saved the project to %1.")
                .arg(QDir::toNativeSeparators(path)),
            3000, StatusSeverity::Success);
        reply(AgentToolResult::text(QStringLiteral("Saved %1.").arg(path)));
    };
    registry->registerTool(save);
}

}  // namespace traceview
