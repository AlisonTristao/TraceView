#include "workspacemanager.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace traceview {

WorkspaceManager& WorkspaceManager::instance() {
    static WorkspaceManager manager;
    return manager;
}

WorkspaceManager::WorkspaceManager() {
    reset();
}

int WorkspaceManager::indexOf(const QString& id) const {
    for (int i = 0; i < m_workspaces.size(); ++i) {
        if (m_workspaces[i].id == id) {
            return i;
        }
    }
    return -1;
}

QJsonObject WorkspaceManager::dashboardFor(const QString& id) const {
    const int index = indexOf(id);
    return index >= 0 ? m_workspaces[index].dashboard : QJsonObject();
}

void WorkspaceManager::setDashboardFor(const QString& id, const QJsonObject& dashboard) {
    const int index = indexOf(id);
    if (index >= 0) {
        m_workspaces[index].dashboard = dashboard;
    }
}

QString WorkspaceManager::nameFor(const QString& id) const {
    const int index = indexOf(id);
    return index >= 0 ? m_workspaces[index].name : QString();
}

QString WorkspaceManager::iconFor(const QString& id) const {
    const int index = indexOf(id);
    return index >= 0 ? m_workspaces[index].icon : QString();
}

void WorkspaceManager::setIconFor(const QString& id, const QString& icon) {
    const int index = indexOf(id);
    if (index >= 0) {
        m_workspaces[index].icon = icon;
    }
}

QJsonObject WorkspaceManager::appearanceFor(const QString& id) const {
    for (const Workspace& workspace : m_workspaces) {
        if (workspace.id == id) {
            return workspace.appearance;
        }
    }
    return {};
}

void WorkspaceManager::setAppearanceFor(const QString& id, const QJsonObject& appearance) {
    for (Workspace& workspace : m_workspaces) {
        if (workspace.id == id) {
            workspace.appearance = appearance;
            return;
        }
    }
}

QString WorkspaceManager::renameWorkspace(const QString& id, const QString& name) {
    const int index = indexOf(id);
    const QString trimmed = name.trimmed();
    if (index < 0 || trimmed.isEmpty()) {
        return QString();
    }
    m_workspaces[index].name = disambiguate(trimmed, id);
    return m_workspaces[index].name;
}

QString WorkspaceManager::disambiguate(const QString& name, const QString& ignoreId) const {
    const auto taken = [this, &ignoreId](const QString& candidate) {
        return std::any_of(m_workspaces.cbegin(), m_workspaces.cend(),
                           [&](const Workspace& workspace) {
                               return workspace.id != ignoreId && workspace.name == candidate;
                           });
    };
    if (!taken(name)) {
        return name;
    }

    int suffix = 2;
    QString candidate;
    do {
        candidate = QStringLiteral("%1 %2").arg(name).arg(suffix++);
    } while (taken(candidate));
    return candidate;
}

QString WorkspaceManager::addWorkspace(const QString& name, const QJsonObject& dashboard) {
    Workspace workspace;
    workspace.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    workspace.name = disambiguate(name);
    workspace.dashboard = dashboard;
    m_workspaces.append(workspace);
    return workspace.id;
}

QString WorkspaceManager::createWorkspace(const QString& name) {
    const QString id = addWorkspace(name, QJsonObject());
    m_activeId = id;
    return id;
}

void WorkspaceManager::removeWorkspace(const QString& id) {
    if (m_workspaces.size() <= 1) {
        return;
    }
    const int index = indexOf(id);
    if (index < 0) {
        return;
    }

    m_workspaces.remove(index);
    if (m_activeId == id) {
        m_activeId = m_workspaces.first().id;
    }
}

void WorkspaceManager::setActiveId(const QString& id) {
    if (indexOf(id) >= 0) {
        m_activeId = id;
    }
}

QJsonObject WorkspaceManager::toJson() const {
    QJsonArray list;
    for (const Workspace& workspace : m_workspaces) {
        QJsonObject entry;
        entry["id"] = workspace.id;
        entry["name"] = workspace.name;
        // Omitted rather than written empty: a project that never picked an
        // icon stays byte-identical to what older builds saved.
        if (!workspace.icon.isEmpty()) {
            entry["icon"] = workspace.icon;
        }
        entry["dashboard"] = workspace.dashboard;
        // Omitted when not pinned, same reasoning as "icon" above.
        if (!workspace.appearance.isEmpty()) {
            entry["appearance"] = workspace.appearance;
        }
        list.append(entry);
    }

    QJsonObject object;
    object["activeId"] = m_activeId;
    object["list"] = list;
    return object;
}

void WorkspaceManager::fromJson(const QJsonObject& object) {
    const QJsonArray list = object.value("list").toArray();
    if (list.isEmpty()) {
        reset();
        return;
    }

    QVector<Workspace> workspaces;
    QSet<QString> fileIds;
    for (const QJsonValue& value : list) {
        fileIds.insert(value.toObject().value("id").toString());
    }
    QSet<QString> loadedIds;
    for (const QJsonValue& value : list) {
        const QJsonObject entryObject = value.toObject();
        QString id = entryObject.value("id").toString();
        if (id.isEmpty()) {
            continue;
        }
        if (loadedIds.contains(id)) {
            // The same id twice (a file merged by hand): the second could
            // never be shown. The new one is the same on every load.
            const QString repeated = id;
            for (int n = 2; fileIds.contains(id) || loadedIds.contains(id); ++n) {
                id = QUuid::createUuidV5(QUuid(), QStringLiteral("%1#%2").arg(repeated).arg(n))
                         .toString(QUuid::WithoutBraces);
            }
        }
        loadedIds.insert(id);
        Workspace workspace;
        workspace.id = id;
        workspace.name = entryObject.value("name").toString();
        workspace.icon = entryObject.value("icon").toString();
        workspace.appearance = entryObject.value("appearance").toObject();
        workspace.dashboard = entryObject.value("dashboard").toObject();
        workspaces.append(workspace);
    }
    if (workspaces.isEmpty()) {
        reset();
        return;
    }

    m_workspaces = workspaces;
    const QString activeId = object.value("activeId").toString();
    m_activeId = indexOf(activeId) >= 0 ? activeId : m_workspaces.first().id;
}

void WorkspaceManager::reset() {
    m_workspaces.clear();
    // WorkspaceManager is not a QObject, so tr() isn't available here; use
    // QCoreApplication::translate() with an explicit context instead, same
    // as ProjectStore's error strings.
    m_activeId =
        addWorkspace(QCoreApplication::translate("WorkspaceManager", "Default"), QJsonObject());
}

}  // namespace traceview
