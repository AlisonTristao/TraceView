#include <QAction>
#include <QMenu>
#include <QLabel>
#include <QLayout>
#include <QTreeWidget>
#include <QSettings>
#include <QTabBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUndoStack>
#include <QtTest>

#include "core/mainwindow.h"
#include "core/startuploadingoverlay.h"
#include "core/appnavbar.h"
#include "core/workspacestrip.h"
#include "project/workspacemanager.h"
#include "core/usermodemanager.h"
#include "dashboard/dashboardgrid.h"
#include "preferences/appsettings.h"
#include "usermodedefaults.h"

using namespace traceview;

class TestMainWindowChrome : public QObject {
    Q_OBJECT

private slots:
    void userPreviewKeepsManualSizes();
    void closesWithEditsToUndo();
};

void TestMainWindowChrome::userPreviewKeepsManualSizes() {
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_mainwindowchrome");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);

    MainWindow window;
    window.show();
    // Startup ends by opening Home; on a busy machine that landed mid-test.
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<StartupLoadingOverlay*>() == nullptr, 10000);
    auto* tabs = window.findChild<QTabBar*>();
    auto* selector = window.findChild<QToolButton*>("screenSizeButton");
    auto* grid = window.findChild<DashboardGrid*>();
    auto* options = window.findChild<QToolButton*>("optionsButton");
    auto* deviceStatus = window.findChild<QLabel*>("deviceStatusLabel");
    auto* homeButton = window.findChild<QToolButton*>("homeButton");
    QVERIFY(homeButton);
    QVERIFY(tabs);
    QVERIFY(selector);
    QVERIFY(grid);
    QVERIFY(options);
    QVERIFY(deviceStatus);
    auto* navBar = window.findChild<AppNavBar*>();
    auto* strip = window.findChild<WorkspaceStrip*>();
    auto* statusRow = window.findChild<QWidget*>("statusRow");
    QVERIFY(navBar);
    QVERIFY(strip);
    QVERIFY(statusRow);
    // Desktop, no preview: the status row, not the compact nav bar.
    QVERIFY(statusRow->isVisible());
    QVERIFY(!navBar->isVisible());
    // User mode has no Robots item.
    QVERIFY(!navBar->robotsButton()->isVisibleTo(navBar));
    QVERIFY(!tabs->isVisible());
    QVERIFY(!selector->isVisible());
    QCOMPARE(selector->parentWidget()->objectName(), QString("statusRow"));

    auto& manager = UserModeManager::instance();
    QVERIFY(manager.login(kDefaultAdminUsername, kDefaultAdminPassword));
    QVERIFY(tabs->isVisible());
    QVERIFY(selector->isVisible());
    const auto sizes = selector->menu()->actions();
    QCOMPARE(sizes.size(), 3);
    QCOMPARE(sizes[0]->text(), QString("Small"));
    QCOMPARE(sizes[1]->text(), QString("Medium"));
    QCOMPARE(sizes[2]->text(), QString("Large"));

    const auto previewAction = [&window]() -> QAction* {
        for (auto* action : window.findChildren<QAction*>()) {
            if (action->text() == "View as user") {
                return action;
            }
        }
        return nullptr;
    };
    QVERIFY(previewAction());
    // Found by label: Home comes first, then Dashboard and Devices.
    const auto tabIndex = [tabs](const QString& text) {
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == text) {
                return i;
            }
        }
        return -1;
    };
    const int dashboardTab = tabIndex(QStringLiteral("Dashboard"));
    const int devicesTab = tabIndex(QStringLiteral("Devices"));
    QVERIFY(dashboardTab >= 0);
    QVERIFY(devicesTab >= 0);
    // The Robots nav item appears with Developer mode.
    QVERIFY(navBar->robotsButton()->isVisibleTo(navBar));
    // The workspace strip belongs to the Dashboard tab only.
    const int homeTab = tabIndex(QStringLiteral("Home"));
    QVERIFY(homeTab >= 0);
    tabs->setCurrentIndex(homeTab);
    QVERIFY(!strip->isVisible());
    tabs->setCurrentIndex(devicesTab);
    QVERIFY(!strip->isVisible());
    tabs->setCurrentIndex(dashboardTab);
    QVERIFY(strip->isVisible());
    tabs->setCurrentIndex(devicesTab);
    previewAction()->trigger();
    QTRY_VERIFY(!tabs->isVisible());
    QCOMPARE(tabs->currentIndex(), dashboardTab);
    QVERIFY(selector->isVisible());
    QVERIFY(previewAction()->isChecked());
    QCOMPARE(manager.mode(), UserModeManager::UserMode::Developer);

    for (int i = 0; i < sizes.size(); ++i) {
        sizes[i]->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(int(grid->currentBreakpoint()), sizes[i]->data().toInt());
        QVERIFY(sizes[i]->isChecked());
        QVERIFY(!tabs->isVisible());
        QVERIFY(selector->isVisible());
        QCOMPARE(options->parentWidget(), deviceStatus->parentWidget());
        // Options first, then the Home button, then the device strip.
        QCOMPARE(options->parentWidget()->layout()->indexOf(options), 0);
        QCOMPARE(options->parentWidget()->layout()->indexOf(homeButton), 1);
        QCOMPARE(options->parentWidget()->layout()->indexOf(deviceStatus), 2);
        QCOMPARE(options->isVisible(), i < 2);
        // Phone/Tablet preview = compact chrome: the nav bar replaces the
        // status row, and the size selector moves up beside the options
        // button so the preview can still be left.
        QCOMPARE(navBar->isVisible(), i < 2);
        QVERIFY(strip->isVisible());
        QCOMPARE(statusRow->isVisible(), i >= 2);
        QCOMPARE(selector->parentWidget(), i < 2 ? options->parentWidget() : statusRow);
    }
    // Compact chrome: the nav bar's items drive the ribbon's tab.
    sizes[0]->trigger();
    QCoreApplication::processEvents();
    QVERIFY(navBar->isVisible());
    // The page follows the canvas height, undone and redone too.
    const int onePage = grid->minimumHeight();
    grid->growCanvasHeight();
    grid->growCanvasHeight();
    const int grown = grid->minimumHeight();
    QVERIFY(grown > onePage);
    grid->undoStack()->undo();
    grid->undoStack()->undo();
    QCOMPARE(grid->minimumHeight(), onePage);
    grid->undoStack()->redo();
    grid->undoStack()->redo();
    QCOMPARE(grid->minimumHeight(), grown);
    grid->undoStack()->undo();
    grid->undoStack()->undo();
    navBar->homeButton()->click();
    QCOMPARE(tabs->currentIndex(), homeTab);
    QVERIFY(navBar->homeButton()->isChecked());
    QVERIFY(!strip->isVisible());
    navBar->dashboardButton()->click();
    QCOMPARE(tabs->currentIndex(), dashboardTab);
    QVERIFY(navBar->dashboardButton()->isChecked());
    QVERIFY(strip->isVisible());
    previewAction()->trigger();
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(!previewAction()->isChecked());

    previewAction()->trigger();
    QTRY_VERIFY(!tabs->isVisible());
    manager.logout();
    auto* switcher = strip;
    auto* subscriptions = window.findChild<QTreeWidget*>("subscriptionsWorkspace");
    QVERIFY(switcher);
    QVERIFY(subscriptions);
    auto& workspaces = WorkspaceManager::instance();
    const QString originalId = workspaces.activeId();
    const auto originalDashboard = grid->toJson();
    const auto workspaceCount = workspaces.workspaces().size();
    switcher->workspaceSelected("builtin:subscriptions");
    QVERIFY(subscriptions->isVisible());
    QVERIFY(!grid->isVisible());
    QCOMPARE(workspaces.activeId(), originalId);
    QCOMPARE(workspaces.workspaces().size(), workspaceCount);
    QCOMPARE(grid->toJson(), originalDashboard);
    QCOMPARE(subscriptions->topLevelItem(0)->text(0), QString("No subscriptions"));
    switcher->workspaceDeleteRequested("builtin:subscriptions");
    QCOMPARE(workspaces.workspaces().size(), workspaceCount);
    switcher->workspaceSelected(originalId);
    QVERIFY(grid->isVisible());
    QVERIFY(!subscriptions->isVisible());
    QCOMPARE(grid->toJson(), originalDashboard);
    QVERIFY(!selector->isVisible());
    QVERIFY(!tabs->isVisible());
    QVERIFY(manager.login(kDefaultAdminUsername, kDefaultAdminPassword));
    QVERIFY(tabs->isVisible());
    QVERIFY(!previewAction()->isChecked());
    manager.logout();
}

// The undo history is cleared, and says so, while the window is being
// destroyed: nothing of the window may answer by then.
void TestMainWindowChrome::closesWithEditsToUndo() {
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
    {
        MainWindow window;
        window.show();
        auto* grid = window.findChild<DashboardGrid*>();
        QVERIFY(grid);
        grid->addItem("led");
        QVERIFY(grid->undoStack()->canUndo());
    }
}

QTEST_MAIN(TestMainWindowChrome)
#include "test_mainwindowchrome.moc"
