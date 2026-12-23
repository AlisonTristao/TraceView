#include <QFile>
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "preferences/appsettings.h"
#include "project/projectstore.h"

using namespace traceview;

// A project file written by a newer TraceView opens, but nothing replaces it
// without being told to -- and an assistant gets an answer, never a dialog
// (which would hang this test).
class TestNewerProject : public QObject {
    Q_OBJECT

private slots:
    void savingOverItTakesAnExplicitPath();
};

void TestNewerProject::savingOverItTakesAnExplicitPath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_newerproject");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
    AppSettings::instance().setAgentAutoApprove(true);

    const QByteArray original =
        R"({"traceview": {"formatVersion": 99}, "workspaces": {"activeId": "a", "list":
            [{"id": "a", "name": "A", "fromTheFuture": 1, "dashboard": {}}]}})";
    const QString path = dir.filePath("newer.tvproj");
    QString error;
    QVERIFY(ProjectStore::writeFile(path, original, {}, &error));

    MainWindow window;
    auto* tools = window.findChild<ToolRegistry*>();
    QVERIFY(tools);
    const auto call = [tools](const QString& tool, const QJsonObject& args) {
        AgentToolResult result;
        tools->call(tool, args, [&result](const AgentToolResult& reply) { result = reply; });
        return result;
    };
    const auto content = [](const QString& file) {
        QFile in(file);
        return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
    };

    const AgentToolResult opened = call("open_project", {{"path", path}});
    QVERIFY(!opened.isError);
    QVERIFY(QJsonDocument(opened.toJson()).toJson().contains("newer TraceView"));

    QVERIFY(call("save_project", {}).isError);
    QCOMPARE(content(path), original);

    const QString copy = dir.filePath("copy.tvproj");
    QVERIFY(!call("save_project", {{"path", copy}}).isError);
    QCOMPARE(content(path), original);
    // The copy is an ordinary project of this version from here on.
    QVERIFY(!call("save_project", {}).isError);
}

QTEST_MAIN(TestNewerProject)
#include "test_newerproject.moc"
