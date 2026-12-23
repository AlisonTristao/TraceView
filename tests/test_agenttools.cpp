// The permission rules of the MCP tools inside the running app: what asks the
// user, that nothing does once everything is allowed, and that access can
// always be taken back.

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QtTest>

#include "agent/agentbridgeserver.h"
#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "core/settingspage.h"
#include "core/usermodemanager.h"
#include "devices/devicesgrid.h"
#include "diagram/diagramscriptruntime.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"
#include "project/workspacemanager.h"
#include "usermodedefaults.h"

using namespace traceview;

namespace {

const QString kProject = QStringLiteral("agenttools-test");
const QString kScript = QStringLiteral("function onTerminal(t) { device.log('ran ' + t); }");

}  // namespace

class TestAgentTools : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void scriptAndOtaAddressNeedHardwareAccess_data();
    void scriptAndOtaAddressNeedHardwareAccess();
    void addingADeviceWithAScriptNeedsHardwareAccess();
    void devicesHistoryNeedsHardwareAccess();
    void yesToAllSaysSoAndCanBeTakenBack();
    void saveProjectAsksBeforeOverwriting();
    void exportsKeepTheirExtension();
    void deletingAWorkspaceHonoursAllowEverything();
    void accessOnForOneRunCanBeTurnedOff();
    void developerViewsNeedDeveloperMode();
    void otaToolsFollowADeviceIntoItsRecovery();
    void hugeCanvasResizeReturns();
    void fullScriptLogStillReportsErrors();

private:
    struct Answer {
        QString text;
        bool isError = false;
        int asked = 0;     // questions shown while the tool ran
        QString question;  // the last one
    };
    // Calls a tool, answering any question with `button`.
    Answer call(const QString& tool, const QJsonObject& args,
                QMessageBox::StandardButton button = QMessageBox::No);
    Device device() const {
        return m_window->findChild<DevicesGrid*>()->devices().first();
    }

    QTemporaryDir m_settings;
    QTemporaryDir m_files;
    std::unique_ptr<MainWindow> m_window;
};

void TestAgentTools::initTestCase() {
    QVERIFY(m_settings.isValid() && m_files.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_agenttools");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);

    Device robot;
    robot.id = QStringLiteral("dev");
    robot.name = QStringLiteral("Robot");
    QFile file(DashboardGallery::pathFor(kProject));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(QJsonObject{{"formatVersion", 1},
                                         {"devices", QJsonObject{{"devices",
                                                                  QJsonArray{deviceToJson(robot)}}}}})
                   .toJson());
    file.close();
    DashboardGallery::setDefaultName(kProject);
}

void TestAgentTools::cleanupTestCase() {
    m_window.reset();
    QFile::remove(DashboardGallery::pathFor(kProject));
}

// A fresh window with one device that has neither a link nor a script.
void TestAgentTools::init() {
    AppSettings::instance().setAgentAutoApprove(false);
    m_window = std::make_unique<MainWindow>();
    m_window->show();
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findChild<DiagramScriptRuntime*>(), 10000);
    QCOMPARE(m_window->findChild<DevicesGrid*>()->devices().size(), 1);
}

TestAgentTools::Answer TestAgentTools::call(const QString& tool, const QJsonObject& args,
                                            QMessageBox::StandardButton button) {
    Answer answer;
    QTimer clicker;
    connect(&clicker, &QTimer::timeout, this, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            ++answer.asked;
            answer.question = box->text() + box->informativeText();
            box->button(button)->click();
        }
    });
    clicker.start(10);
    m_window->findChild<ToolRegistry*>()->call(
        tool, args, [&answer](const AgentToolResult& result) {
            answer.text = QString::fromUtf8(QJsonDocument(result.toJson()).toJson());
            answer.isError = result.isError;
        });
    return answer;
}

void TestAgentTools::scriptAndOtaAddressNeedHardwareAccess_data() {
    QTest::addColumn<QJsonObject>("settings");
    QTest::newRow("script") << QJsonObject{{"script", kScript}};
    QTest::newRow("otaAddress") << QJsonObject{{"otaAddress", "192.0.2.1"}};
}

void TestAgentTools::scriptAndOtaAddressNeedHardwareAccess() {
    QFETCH(QJsonObject, settings);
    const QString key = settings.keys().first();
    const QJsonObject args{{"deviceId", device().id}, {"settings", settings}};

    const Answer declined = call("update_device", args);
    QCOMPARE(declined.asked, 1);
    QVERIFY(declined.isError);
    QCOMPARE(deviceToJson(device()).value(key).toString(), QString());

    AppSettings::instance().setAgentAutoApprove(true);
    const Answer granted = call("update_device", args);
    QCOMPARE(granted.asked, 0);
    QVERIFY(!granted.isError);
    QCOMPARE(deviceToJson(device()).value(key), settings.value(key));

    // What needs no permission still doesn't.
    AppSettings::instance().setAgentAutoApprove(false);
    QCOMPARE(call("update_device", {{"deviceId", device().id},
                                    {"settings", QJsonObject{{"description", "x"}}}})
                 .asked,
             0);
}

void TestAgentTools::addingADeviceWithAScriptNeedsHardwareAccess() {
    const QJsonObject args{{"name", "Second"}, {"settings", QJsonObject{{"script", kScript}}}};
    const Answer declined = call("add_device", args);
    QCOMPARE(declined.asked, 1);
    QVERIFY(declined.isError);
    auto* grid = m_window->findChild<DevicesGrid*>();
    QCOMPARE(grid->devices().size(), 1);

    AppSettings::instance().setAgentAutoApprove(true);
    const Answer granted = call("add_device", args);
    QCOMPARE(granted.asked, 0);
    QVERIFY(!granted.isError);
    QCOMPARE(grid->devices().size(), 2);
    QCOMPARE(grid->devices().last().script, kScript);
}

void TestAgentTools::devicesHistoryNeedsHardwareAccess() {
    auto* grid = m_window->findChild<DevicesGrid*>();
    Device changed = device();
    changed.otaAddress = QStringLiteral("192.0.2.1");
    grid->updateDevice(changed);
    const QJsonObject args{{"target", "devices"}};

    // Taking the address away reaches nothing; bringing it back does.
    QCOMPARE(call("undo", args).asked, 0);
    QVERIFY(device().otaAddress.isEmpty());
    const Answer declined = call("redo", args);
    QCOMPARE(declined.asked, 1);
    QVERIFY(declined.isError);
    QVERIFY(device().otaAddress.isEmpty());

    AppSettings::instance().setAgentAutoApprove(true);
    QCOMPARE(call("redo", args).asked, 0);
    QCOMPARE(device().otaAddress, changed.otaAddress);

    // A removed device comes back with its address.
    AppSettings::instance().setAgentAutoApprove(false);
    grid->removeDevice(changed.id);
    QCOMPARE(call("undo", args).asked, 1);
    QVERIFY(grid->devices().isEmpty());
}

void TestAgentTools::yesToAllSaysSoAndCanBeTakenBack() {
    const QJsonObject args{{"deviceId", device().id},
                           {"settings", QJsonObject{{"otaAddress", "192.0.2.1"}}}};
    const Answer first = call("update_device", args, QMessageBox::YesToAll);
    QCOMPARE(first.asked, 1);
    QVERIFY2(first.question.contains("everything from now on"), qPrintable(first.question));
    QVERIFY(!first.isError);
    QVERIFY(AppSettings::instance().agentAutoApprove());
    QCOMPARE(call("update_device", args).asked, 0);

    // The assistant access itself is off here; the grant stays revocable.
    SettingsPage page;
    auto* approve = page.findChild<QCheckBox*>("agentAutoApprove");
    QVERIFY(approve && approve->isChecked());
    QVERIFY(approve->isEnabled());
    approve->click();
    QVERIFY(!AppSettings::instance().agentAutoApprove());
    QCOMPARE(call("update_device", args).asked, 1);
}

void TestAgentTools::saveProjectAsksBeforeOverwriting() {
    const QString path = m_files.filePath("other.tvproj");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("mine");
    file.close();
    const auto content = [&path] {
        QFile saved(path);
        return saved.open(QIODevice::ReadOnly) ? saved.readAll() : QByteArray();
    };

    const Answer declined = call("save_project", {{"path", path}});
    QCOMPARE(declined.asked, 1);
    QVERIFY(declined.isError);
    QCOMPARE(content(), QByteArray("mine"));

    AppSettings::instance().setAgentAutoApprove(true);
    const Answer granted = call("save_project", {{"path", path}});
    QCOMPARE(granted.asked, 0);
    QVERIFY(!granted.isError);
    QVERIFY(content() != "mine");

    // Now it is the open file: saving over it is what saving means.
    AppSettings::instance().setAgentAutoApprove(false);
    QCOMPARE(call("save_project", {{"path", path}}).asked, 0);
}

void TestAgentTools::exportsKeepTheirExtension() {
    QVERIFY(!call("export_gallery_dashboard", {{"path", m_files.filePath("a.hta")}}).isError);
    QVERIFY(!QFile::exists(m_files.filePath("a.hta")));
    QVERIFY(QFile::exists(m_files.filePath("a.hta.tvproj")));

    // Onto its own source: refused, and the dashboard is still there.
    const QString own = DashboardGallery::pathFor(kProject);
    const Answer itself = call("export_gallery_dashboard", {{"name", kProject}, {"path", own}},
                               QMessageBox::Yes);
    QVERIFY(itself.isError);
    QVERIFY(QFileInfo(own).size() > 0);

    QVERIFY(!call("export_btp_traffic", {{"path", m_files.filePath("b.bat")}}).isError);
    QVERIFY(!QFile::exists(m_files.filePath("b.bat")));
    QVERIFY(QFile::exists(m_files.filePath("b.bat.jsonl")));
    QVERIFY(!call("export_btp_traffic", {{"path", m_files.filePath("c.csv")}}).isError);
    QVERIFY(QFile::exists(m_files.filePath("c.csv")));
}

void TestAgentTools::deletingAWorkspaceHonoursAllowEverything() {
    QVERIFY(!call("create_workspace", {{"name", "Extra"}}).isError);
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QJsonObject args{{"workspaceId", workspaces.activeId()}};
    const int count = workspaces.workspaces().size();
    QCOMPARE(call("delete_workspace", args).asked, 1);
    QCOMPARE(workspaces.workspaces().size(), count);

    AppSettings::instance().setAgentAutoApprove(true);
    QCOMPARE(call("delete_workspace", args).asked, 0);
    QCOMPARE(workspaces.workspaces().size(), count - 1);
}

void TestAgentTools::accessOnForOneRunCanBeTurnedOff() {
    AppSettings& settings = AppSettings::instance();
    SettingsPage page;
    auto* access = page.findChild<QCheckBox*>("agentBridge");
    QVERIFY(access && !access->isChecked());

    settings.allowAgentBridgeThisRun();
    QVERIFY(access->isChecked());
    QVERIFY(!settings.agentBridgeEnabled());  // for this run only

    access->click();
    QVERIFY(!access->isChecked());
    QVERIFY(!settings.agentBridgeActive());
    QVERIFY(!m_window->findChild<AgentBridgeServer*>());
}

void TestAgentTools::developerViewsNeedDeveloperMode() {
    UserModeManager& users = UserModeManager::instance();
    QCOMPARE(users.mode(), UserModeManager::UserMode::User);
    for (const char* view : {"devices", "ota", "btp_monitor"}) {
        QVERIFY2(call("show_view", {{"view", view}}).isError, view);
    }
    QVERIFY(!call("show_view", {{"view", "dashboard"}}).isError);
    AppSettings::instance().setAgentAutoApprove(true);
    QVERIFY(!call("show_view", {{"view", "ota"}}).isError);
    QTest::qWait(20);
    AppSettings::instance().setAgentAutoApprove(false);
    QVERIFY(users.login(kDefaultAdminUsername, kDefaultAdminPassword));
    QVERIFY(!call("show_view", {{"view", "devices"}}).isError);
    QTest::qWait(20);
    users.logout();
}

// The endpoint a device announced goes away with its connection, which is just
// when its recovery starts to answer there.
void TestAgentTools::otaToolsFollowADeviceIntoItsRecovery() {
    const QJsonObject args{{"deviceId", device().id}, {"firmwarePath", "C:/no/such/file.bin"}};
    QVERIFY(call("ota_upload", args).text.contains("No address"));

    auto* grid = m_window->findChild<DevicesGrid*>();
    DeviceInfoRecord endpoint;
    endpoint.key = QStringLiteral("ota_endpoint");
    endpoint.value = QStringLiteral("robot.local");
    grid->setDeviceReportedInfo(device().id, {endpoint});
    grid->setDeviceReportedInfo(device().id, {});
    QVERIFY(device().reportedInfo.isEmpty());
    QVERIFY(call("ota_upload", args).text.contains("No file"));
}

void TestAgentTools::hugeCanvasResizeReturns() {
    QVERIFY(!call("set_layout", {{"layout", "small"}}).isError);
    QElapsedTimer timer;
    timer.start();
    const Answer answer = call("resize_canvas", {{"steps", 300000}});
    QVERIFY(!answer.isError);
    QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
}

void TestAgentTools::fullScriptLogStillReportsErrors() {
    AppSettings::instance().setAgentAutoApprove(true);
    auto* runtime = m_window->findChild<DiagramScriptRuntime*>();
    for (int i = 0; i < 250; ++i) {
        runtime->log(QStringLiteral("line"));
    }
    const Answer answer =
        call("set_device_script", {{"deviceId", device().id}, {"script", "nonsense("}});
    QVERIFY2(answer.text.contains("Error"), qPrintable(answer.text));
}

QTEST_MAIN(TestAgentTools)
#include "test_agenttools.moc"
