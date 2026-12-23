// Device scripts inside the running app: every way the project's script can
// change (edit, undo, redo, the editor's Cancel) reaches the device's engine, and one that came with a
// project file waits for the user.

#include <QDialogButtonBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QApplication>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QtTest>

#include "agent/toolregistry.h"
#include "core/mainwindow.h"
#include "devices/devicecard.h"
#include "devices/devicesgrid.h"
#include "diagram/diagramblockconfigdialog.h"
#include "diagram/diagramscriptruntime.h"
#include "diagram/scriptreviewdialog.h"
#include "diagram/scripttrust.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"

using namespace traceview;

namespace {

const QString kProject = QStringLiteral("devicescripts-test");

// A script that answers each terminal line with its own name.
QString echo(const QString& name) {
    return QStringLiteral("function onTerminal(t) { device.log('%1 ' + t); }").arg(name);
}

}  // namespace

class TestDeviceScripts : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void undoAndRedoReachTheRunningScript();
    void cancelInTheEditorKeepsTheSavedScript();
    void projectScriptWaitsForTheUser();
    void undoDoesNotStartAnUnacceptedScript();
    void editorOffersToRunAnUnacceptedScript();
    void assistantOpensAProject_data();
    void assistantOpensAProject();

private:
    static QString writeProject(const QString& script);
    // Opens it as the startup project. Its one device has `script`.
    void openProject(MainWindow& window, const QString& script);
    static QString answer(MainWindow& window, const QString& line);

    QTemporaryDir m_settings;
};

void TestDeviceScripts::initTestCase() {
    QVERIFY(m_settings.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_devicescripts");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
}

void TestDeviceScripts::cleanupTestCase() {
    QFile::remove(DashboardGallery::pathFor(kProject));
}

QString TestDeviceScripts::writeProject(const QString& script) {
    Device device;
    device.id = QStringLiteral("dev");
    device.name = QStringLiteral("Robot");
    device.script = script;
    QFile file(DashboardGallery::pathFor(kProject));
    if (!file.open(QIODevice::WriteOnly)) {
        return QString();
    }
    file.write(QJsonDocument(QJsonObject{
                                 {"formatVersion", 1},
                                 {"devices", QJsonObject{{"devices",
                                                          QJsonArray{deviceToJson(device)}}}}})
                   .toJson());
    return file.fileName();
}

void TestDeviceScripts::openProject(MainWindow& window, const QString& script) {
    QVERIFY(!writeProject(script).isEmpty());
    DashboardGallery::setDefaultName(kProject);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<DiagramScriptRuntime*>(), 10000);
}

QString TestDeviceScripts::answer(MainWindow& window, const QString& line) {
    auto* runtime = window.findChild<DiagramScriptRuntime*>();
    const int before = runtime->recentLog().size();
    runtime->handleTerminal(line);
    return runtime->recentLog().mid(before).join('|');
}

void TestDeviceScripts::undoAndRedoReachTheRunningScript() {
    MainWindow window;
    openProject(window, QString());
    auto* grid = window.findChild<DevicesGrid*>();
    Device device = grid->devices().first();
    ScriptTrust::accept(echo("A"));
    ScriptTrust::accept(echo("B"));
    device.script = echo("A");
    grid->updateDevice(device);
    QCOMPARE(answer(window, "1"), QStringLiteral("A 1"));
    device.script = echo("B");
    grid->updateDevice(device);
    QCOMPARE(answer(window, "2"), QStringLiteral("B 2"));
    grid->undoStack()->undo();
    QCOMPARE(answer(window, "3"), QStringLiteral("A 3"));
    grid->undoStack()->redo();
    QCOMPARE(answer(window, "4"), QStringLiteral("B 4"));
    // Live state goes through the same path and must not restart it.
    device.script = QStringLiteral("var n = 0; function onTerminal(t) { device.log('' + ++n); }");
    ScriptTrust::accept(device.script);
    grid->updateDevice(device);
    QCOMPARE(answer(window, "5"), QStringLiteral("1"));
    grid->setDeviceConnected(device.id, true);
    QCOMPARE(answer(window, "6"), QStringLiteral("2"));
}

void TestDeviceScripts::cancelInTheEditorKeepsTheSavedScript() {
    MainWindow window;
    openProject(window, QString());
    auto* grid = window.findChild<DevicesGrid*>();
    Device device = grid->devices().first();
    device.script = echo("saved");
    ScriptTrust::accept(device.script);
    grid->updateDevice(device);

    bool tried = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<DiagramBlockConfigDialog*>();
        QVERIFY(dialog);
        for (auto* edit : dialog->findChildren<QPlainTextEdit*>()) {
            if (!edit->isReadOnly()) {
                edit->setPlainText(echo("broken") + "\nnothing.here();");
            }
        }
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        buttons->button(QDialogButtonBox::Ok)->click();
        tried = dialog->isVisible();  // still open: the script failed
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    emit grid->scriptRequested(device.id);
    QVERIFY(tried);
    QCOMPARE(answer(window, "1"), QStringLiteral("saved 1"));
}

void TestDeviceScripts::projectScriptWaitsForTheUser() {
    const QString script = echo("from a file");
    {
        MainWindow window;
        openProject(window, script);
        QCOMPARE(answer(window, "1"), QString());
        QTRY_VERIFY(window.findChild<ScriptReviewDialog*>());
        auto* question = window.findChild<ScriptReviewDialog*>();
        QVERIFY(!question->isModal());
        QVERIFY(question->findChild<QLabel*>("scriptDevices")->text().contains("Robot"));
        QVERIFY(window.findChild<DeviceCard*>()->isScriptOff());
        question->reject();
        QCOMPARE(answer(window, "2"), QString());
    }
    {
        MainWindow window;
        openProject(window, script);
        QTRY_VERIFY(window.findChild<ScriptReviewDialog*>());
        window.findChild<ScriptReviewDialog*>()->accept();
        QCOMPARE(answer(window, "3"), QStringLiteral("from a file 3"));
        QVERIFY(!window.findChild<DeviceCard*>()->isScriptOff());
    }
    // Accepted once: not asked again.
    MainWindow window;
    openProject(window, script);
    QCOMPARE(answer(window, "4"), QStringLiteral("from a file 4"));
    QTest::qWait(100);
    QVERIFY(!window.findChild<ScriptReviewDialog*>());
}

void TestDeviceScripts::undoDoesNotStartAnUnacceptedScript() {
    MainWindow window;
    openProject(window, echo("unknown"));
    auto* grid = window.findChild<DevicesGrid*>();
    Device device = grid->devices().first();
    device.script = echo("mine");
    ScriptTrust::accept(device.script);
    grid->updateDevice(device);
    QCOMPARE(answer(window, "1"), QStringLiteral("mine 1"));
    grid->undoStack()->undo();
    QCOMPARE(answer(window, "2"), QString());
    QVERIFY(window.findChild<DeviceCard*>()->isScriptOff());
    // Removing the device and undoing that creates a new engine.
    grid->removeDevice(device.id);
    grid->undoStack()->undo();
    QCOMPARE(answer(window, "3"), QString());
}

void TestDeviceScripts::editorOffersToRunAnUnacceptedScript() {
    MainWindow window;
    openProject(window, echo("read me"));
    auto* grid = window.findChild<DevicesGrid*>();
    // OK without a change only closes it.
    QTimer::singleShot(0, &window, [&] {
        window.findChild<DiagramBlockConfigDialog*>()
            ->findChild<QDialogButtonBox*>()
            ->button(QDialogButtonBox::Ok)
            ->click();
    });
    emit grid->scriptRequested(QStringLiteral("dev"));
    QCOMPARE(answer(window, "1"), QString());

    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<DiagramBlockConfigDialog*>();
        dialog->findChild<QPushButton*>("runScriptButton")->click();
        dialog->reject();
    });
    emit grid->scriptRequested(QStringLiteral("dev"));
    QCOMPARE(answer(window, "2"), QStringLiteral("read me 2"));
}

void TestDeviceScripts::assistantOpensAProject_data() {
    QTest::addColumn<bool>("allowEverything");
    QTest::newRow("everything allowed") << true;
    QTest::newRow("asks") << false;
}

void TestDeviceScripts::assistantOpensAProject() {
    QFETCH(bool, allowEverything);
    MainWindow window;
    openProject(window, QString());
    AppSettings::instance().setAgentAutoApprove(allowEverything);
    const QString path = writeProject(echo(QStringLiteral("agent %1").arg(allowEverything)));

    // The question about opening the project itself, answered with Yes.
    int asked = 0;
    QTimer clicker;
    connect(&clicker, &QTimer::timeout, &window, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            ++asked;
            box->button(QMessageBox::Yes)->click();
        }
    });
    clicker.start(20);
    QString text;
    window.findChild<ToolRegistry*>()->call(
        "open_project", QJsonObject{{"path", path}}, [&text](const AgentToolResult& result) {
            text = QString::fromUtf8(QJsonDocument(result.toJson()).toJson());
        });
    // Answered already: nothing about the scripts held the call up.
    QVERIFY2(text.contains("Opened"), qPrintable(text));
    QCOMPARE(asked, allowEverything ? 0 : 1);
    QCOMPARE(text.contains("Robot"), !allowEverything);
    QCOMPARE(answer(window, "1").isEmpty(), !allowEverything);
    QTest::qWait(100);
    QCOMPARE(window.findChild<ScriptReviewDialog*>() == nullptr, allowEverything);
    AppSettings::instance().setAgentAutoApprove(false);
}

QTEST_MAIN(TestDeviceScripts)
#include "test_devicescripts.moc"
