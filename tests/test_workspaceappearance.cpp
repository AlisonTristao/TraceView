#include <QAbstractButton>
#include <QApplication>
#include <QJsonDocument>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include "agent/toolregistry.h"
#include "core/appearancecatalog.h"
#include "core/mainwindow.h"
#include "core/settingspage.h"
#include "preferences/appsettings.h"
#include "project/workspacemanager.h"
#include "traceview/thememanager.h"

using namespace traceview;

// The app-wide look and the looks pinned to workspaces stay apart: creating
// or deleting a workspace shows the look of the one that comes up, and the
// app-wide look is on record before any pinned one is shown. Also the
// Settings page's number fields, which apply what was typed, not its digits.
class TestWorkspaceAppearance : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void theAppWideLookIsRecordedAtFirstStart();
    void aNewWorkspaceFollowsTheAppWideLook();
    void deletingShowsTheNextWorkspacesLook();
    void numbersApplyOnceTyped();

private:
    static QString palette() { return ThemeManager::instance().currentTheme().id; }
    static QString savedPalette() {
        return QJsonDocument::fromJson(QSettings().value("appearance/global").toByteArray())
            .object()
            .value("palette")
            .toString();
    }
    static AgentToolResult call(MainWindow& window, const QString& tool,
                                const QJsonObject& args) {
        AgentToolResult result;
        window.findChild<ToolRegistry*>()->call(
            tool, args, [&result](const AgentToolResult& reply) { result = reply; });
        return result;
    }

    QTemporaryDir m_settingsDir;
};

void TestWorkspaceAppearance::initTestCase() {
    QVERIFY(m_settingsDir.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_workspaceappearance");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
    AppSettings::instance().setAgentAutoApprove(true);
}

void TestWorkspaceAppearance::init() {
    QSettings().remove("appearance/global");
    WorkspaceManager::instance().reset();
    ThemeManager::instance().setTheme("dark");
}

void TestWorkspaceAppearance::theAppWideLookIsRecordedAtFirstStart() {
    {
        MainWindow window;
        QCOMPARE(savedPalette(), QStringLiteral("dark"));
        QVERIFY(!call(window, "pin_workspace_appearance", {{"pinned", true}}).isError);
        call(window, "set_appearance", {{"values", QJsonObject{{"palette", "light"}}}});
        QCOMPARE(palette(), QStringLiteral("light"));
    }
    // The app closed on the pinned look: the next start still knows the
    // app-wide one.
    WorkspaceManager::instance().reset();
    MainWindow window;
    call(window, "create_workspace", {{"name", "two"}});
    QCOMPARE(palette(), QStringLiteral("dark"));
}

void TestWorkspaceAppearance::aNewWorkspaceFollowsTheAppWideLook() {
    MainWindow window;
    call(window, "set_appearance", {{"values", QJsonObject{{"palette", "dark"}}}});
    call(window, "pin_workspace_appearance", {{"pinned", true}});
    call(window, "set_appearance", {{"values", QJsonObject{{"palette", "light"}}}});
    QVERIFY(!call(window, "create_workspace", {{"name", "two"}}).isError);
    QCOMPARE(palette(), QStringLiteral("dark"));
    QCOMPARE(savedPalette(), QStringLiteral("dark"));
}

void TestWorkspaceAppearance::deletingShowsTheNextWorkspacesLook() {
    MainWindow window;
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QString pinnedId = workspaces.activeId();
    call(window, "pin_workspace_appearance", {{"pinned", true}});
    call(window, "set_appearance", {{"values", QJsonObject{{"palette", "light"}}}});
    call(window, "create_workspace", {{"name", "two"}});
    call(window, "set_appearance", {{"values", QJsonObject{{"palette", "dark"}}}});
    const QString secondId = workspaces.activeId();
    QVERIFY(secondId != pinnedId);

    // Answers a question about the deletion, if one comes up.
    QTimer::singleShot(0, qApp, [] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QMessageBox*>(widget)) {
                box->button(QMessageBox::Yes)->click();
            }
        }
    });
    QVERIFY(!call(window, "delete_workspace", {{"workspaceId", secondId}}).isError);
    QCOMPARE(workspaces.activeId(), pinnedId);
    QCOMPARE(palette(), QStringLiteral("light"));
}

void TestWorkspaceAppearance::numbersApplyOnceTyped() {
    AppSettings& settings = AppSettings::instance();
    settings.setRecentProjectsLimit(10);
    SettingsPage page;
    QSpinBox* limit = nullptr;
    const QList<QSpinBox*> spins = page.findChildren<QSpinBox*>();
    for (QSpinBox* spin : spins) {
        QVERIFY2(!spin->keyboardTracking(), qPrintable(spin->suffix()));
        if (spin->minimum() == 1 && spin->maximum() == 50 && spin->value() == 10) limit = spin;
    }
    QVERIFY(limit != nullptr);
    QVector<int> applied;
    connect(&settings, &AppSettings::generalPreferencesChanged, this,
            [&] { applied.append(settings.recentProjectsLimit()); });
    limit->selectAll();
    QTest::keyClicks(limit, "20");
    QVERIFY(applied.isEmpty());
    QTest::keyClick(limit, Qt::Key_Return);
    QCOMPARE(applied, QVector<int>{20});
}

QTEST_MAIN(TestWorkspaceAppearance)
#include "test_workspaceappearance.moc"
