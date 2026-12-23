#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

#include "project/workspacemanager.h"

using traceview::Workspace;
using traceview::WorkspaceManager;

namespace {

// WorkspaceManager::instance() is a process-wide singleton; every test
// resets it first (rather than relying on QTest's declaration-order
// execution like test_projectstore.cpp does) so each one starts from the
// same known state regardless of run order.
class TestWorkspaceManager : public QObject {
    Q_OBJECT

private slots:
    void resetStartsWithOneDefaultWorkspace();
    void createWorkspaceBecomesActiveWithEmptyDashboard();
    void createWorkspaceDisambiguatesDuplicateNames();
    void renameWorkspaceDisambiguatesAgainstOthersOnly();
    void removingActiveWorkspaceMovesActiveIdElsewhere();
    void removingNonActiveWorkspaceLeavesActiveIdUnchanged();
    void removingTheLastWorkspaceIsANoOp();
    void removingAnUnknownIdIsANoOp();
    void toJsonFromJsonRoundTrips();
    void fromJsonOnEmptyInputResets();
    void fromJsonOnMalformedInputResets();
    void repeatedWorkspaceIdsAreToldApart();
};

void TestWorkspaceManager::resetStartsWithOneDefaultWorkspace() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();

    QCOMPARE(manager.workspaces().size(), 1);
    QCOMPARE(manager.activeId(), manager.workspaces().first().id);
    QVERIFY(manager.dashboardFor(manager.activeId()).isEmpty());
}

void TestWorkspaceManager::createWorkspaceBecomesActiveWithEmptyDashboard() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();

    const QString id = manager.createWorkspace("Charts");
    QCOMPARE(manager.workspaces().size(), 2);
    QCOMPARE(manager.activeId(), id);
    QCOMPARE(manager.nameFor(id), QString("Charts"));
    QVERIFY(manager.dashboardFor(id).isEmpty());
}

void TestWorkspaceManager::createWorkspaceDisambiguatesDuplicateNames() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();

    const QString first = manager.createWorkspace("Workspace");
    const QString second = manager.createWorkspace("Workspace");
    QVERIFY(first != second);
    QCOMPARE(manager.nameFor(first), QString("Workspace"));
    QCOMPARE(manager.nameFor(second), QString("Workspace 2"));
}

void TestWorkspaceManager::renameWorkspaceDisambiguatesAgainstOthersOnly() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();

    const QString first = manager.createWorkspace("Charts");
    const QString second = manager.createWorkspace("Logs");
    // Keeping (or re-trimming to) its own name is not a collision.
    QCOMPARE(manager.renameWorkspace(first, "  Charts "), QString("Charts"));
    QCOMPARE(manager.renameWorkspace(second, "Charts"), QString("Charts 2"));
    QCOMPARE(manager.nameFor(second), QString("Charts 2"));
    // Blank or unknown: nothing changes.
    QVERIFY(manager.renameWorkspace(second, "   ").isEmpty());
    QCOMPARE(manager.nameFor(second), QString("Charts 2"));
    QVERIFY(manager.renameWorkspace("no-such-id", "X").isEmpty());
}

void TestWorkspaceManager::removingActiveWorkspaceMovesActiveIdElsewhere() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    const QString defaultId = manager.activeId();
    const QString newId = manager.createWorkspace("Second");
    QCOMPARE(manager.activeId(), newId);

    manager.removeWorkspace(newId);
    QCOMPARE(manager.workspaces().size(), 1);
    QCOMPARE(manager.activeId(), defaultId);
}

void TestWorkspaceManager::removingNonActiveWorkspaceLeavesActiveIdUnchanged() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    const QString defaultId = manager.activeId();
    const QString newId = manager.createWorkspace("Second");
    manager.setActiveId(defaultId);

    manager.removeWorkspace(newId);
    QCOMPARE(manager.workspaces().size(), 1);
    QCOMPARE(manager.activeId(), defaultId);
}

void TestWorkspaceManager::removingTheLastWorkspaceIsANoOp() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    const QString onlyId = manager.activeId();

    manager.removeWorkspace(onlyId);
    QCOMPARE(manager.workspaces().size(), 1);
    QCOMPARE(manager.activeId(), onlyId);
}

void TestWorkspaceManager::removingAnUnknownIdIsANoOp() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    manager.createWorkspace("Second");
    const int countBefore = manager.workspaces().size();

    manager.removeWorkspace("not-a-real-id");
    QCOMPARE(manager.workspaces().size(), countBefore);
}

void TestWorkspaceManager::toJsonFromJsonRoundTrips() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    const QString defaultId = manager.activeId();
    QJsonObject dashboard;
    dashboard["items"] = QJsonArray{QJsonObject{{"id", "abc"}}};
    manager.setDashboardFor(defaultId, dashboard);
    const QString secondId = manager.createWorkspace("Second");
    manager.setIconFor(secondId, "lucide:gauge");
    manager.setActiveId(defaultId);

    const QJsonObject serialized = manager.toJson();
    // An unpicked icon is left out of the file entirely.
    QVERIFY(!serialized["list"].toArray()[0].toObject().contains("icon"));

    manager.reset();  // scramble state before reloading, like ProjectStore::load() would
    manager.fromJson(serialized);

    QCOMPARE(manager.workspaces().size(), 2);
    QCOMPARE(manager.activeId(), defaultId);
    QCOMPARE(manager.dashboardFor(defaultId), dashboard);
    QCOMPARE(manager.nameFor(secondId), QString("Second"));
    QCOMPARE(manager.iconFor(secondId), QString("lucide:gauge"));
    QVERIFY(manager.iconFor(defaultId).isEmpty());
}

void TestWorkspaceManager::fromJsonOnEmptyInputResets() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    manager.createWorkspace("Second");
    QCOMPARE(manager.workspaces().size(), 2);

    manager.fromJson(QJsonObject());
    QCOMPARE(manager.workspaces().size(), 1);
}

void TestWorkspaceManager::fromJsonOnMalformedInputResets() {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    manager.createWorkspace("Second");

    QJsonObject malformed;
    malformed["list"] = QJsonArray{QJsonObject{{"name", "no id field"}}};
    manager.fromJson(malformed);

    QCOMPARE(manager.workspaces().size(), 1);
}

void TestWorkspaceManager::repeatedWorkspaceIdsAreToldApart() {
    const QJsonObject json{{"activeId", "w"},
                           {"list", QJsonArray{QJsonObject{{"id", "w"}, {"name", "One"}},
                                               QJsonObject{{"id", "w"}, {"name", "Two"}},
                                               QJsonObject{{"id", "v"}, {"name", "Three"}}}}};
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.fromJson(json);
    QCOMPARE(manager.workspaces().size(), 3);
    const QString second = manager.workspaces()[1].id;
    QCOMPARE(manager.workspaces()[0].id, QString("w"));
    QVERIFY(second != "w" && second != "v");
    QCOMPARE(manager.workspaces()[2].id, QString("v"));
    QCOMPARE(manager.nameFor(second), QString("Two"));
    QCOMPARE(manager.activeId(), QString("w"));
    // The same file gives the same ids every time.
    manager.fromJson(json);
    QCOMPARE(manager.workspaces()[1].id, second);
}

}  // namespace

QTEST_MAIN(TestWorkspaceManager)
#include "test_workspacemanager.moc"
