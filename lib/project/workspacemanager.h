#pragma once

#include <QJsonObject>
#include <QString>
#include <QVector>

namespace traceview {

// One named dashboard layout. `dashboard` is exactly what DashboardGrid::
// toJson()/fromJson() produce/consume -- WorkspaceManager never looks inside
// it. `icon` is an IconLibrary id ("lucide:gauge") the user picked for the
// workspace's button, or empty for the UI's default -- also opaque here.
struct Workspace {
    QString id;
    QString name;
    QString icon;
    QJsonObject dashboard;
    // Appearance pinned to this workspace (core/appearancecatalog.h snapshot
    // as JSON), applied whenever it becomes active. Empty = follows the
    // app-wide appearance.
    QJsonObject appearance;
};

// Every workspace of the project and the active one. Singleton, no signals:
// MainWindow refreshes the UI after each change and writes the live
// DashboardGrid back (setDashboardFor()) before every save or switch.
// Persisted as the "workspaces" section (docs/DASHBOARD.md "Project file").
class WorkspaceManager {
public:
    static WorkspaceManager& instance();

    const QVector<Workspace>& workspaces() const {
        return m_workspaces;
    }
    QString activeId() const {
        return m_activeId;
    }

    // Empty QJsonObject if `id` is unknown.
    QJsonObject dashboardFor(const QString& id) const;
    // No-op if `id` is unknown.
    void setDashboardFor(const QString& id, const QJsonObject& dashboard);
    // Empty QString if `id` is unknown.
    QString nameFor(const QString& id) const;
    // Empty QString if `id` is unknown or no icon was ever picked.
    QString iconFor(const QString& id) const;
    // No-op if `id` is unknown. Empty `icon` goes back to the default.
    void setIconFor(const QString& id, const QString& icon);
    // Empty QJsonObject if `id` is unknown or has no pinned appearance.
    QJsonObject appearanceFor(const QString& id) const;
    // No-op if `id` is unknown. Empty `appearance` unpins it.
    void setAppearanceFor(const QString& id, const QJsonObject& appearance);
    // Returns the name stored (made unique), or empty if `id` is unknown or
    // `name` blank.
    QString renameWorkspace(const QString& id, const QString& name);

    // Adds a new workspace with an empty dashboard and makes it active.
    // `name` is disambiguated against existing names ("Workspace" ->
    // "Workspace 2") rather than rejected. Returns the new id.
    QString createWorkspace(const QString& name);
    // Never removes the last workspace. If `id` was active, the first one
    // left becomes active; the caller reloads DashboardGrid.
    void removeWorkspace(const QString& id);
    // No-op if `id` is unknown.
    void setActiveId(const QString& id);

    QJsonObject toJson() const;
    // Malformed or empty input resets to a single Default workspace, same
    // as reset() -- covers both a fresh project and an older .tvproj file
    // that predates this section.
    void fromJson(const QJsonObject& object);

    // Back to one "Default" workspace with an empty dashboard, as if the
    // app had just started -- used by New Project and as fromJson()'s
    // fallback.
    void reset();

private:
    WorkspaceManager();

    // Appends `name` (disambiguated) as a fresh workspace with `dashboard`
    // and returns its id, without touching m_activeId.
    QString addWorkspace(const QString& name, const QJsonObject& dashboard);
    // `ignoreId`'s own name never counts as a collision (renaming in place).
    QString disambiguate(const QString& name, const QString& ignoreId = QString()) const;
    int indexOf(const QString& id) const;

    QVector<Workspace> m_workspaces;
    QString m_activeId;
};

}  // namespace traceview
