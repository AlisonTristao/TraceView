// Device scripts inside the running app: every way the project's script can
// change (edit, undo, redo, the editor's Cancel) reaches the device's engine.

#include <QDialogButtonBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QtTest>

#include "core/mainwindow.h"
#include "devices/devicesgrid.h"
#include "diagram/diagramblockconfigdialog.h"
#include "diagram/diagramscriptruntime.h"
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

private:
    // Saves `script` as the one device's in the startup project and opens it.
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

void TestDeviceScripts::openProject(MainWindow& window, const QString& script) {
    Device device;
    device.id = QStringLiteral("dev");
    device.name = QStringLiteral("Robot");
    device.script = script;
    QFile file(DashboardGallery::pathFor(kProject));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(QJsonObject{
                                 {"formatVersion", 1},
                                 {"devices", QJsonObject{{"devices",
                                                          QJsonArray{deviceToJson(device)}}}}})
                   .toJson());
    file.close();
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

QTEST_MAIN(TestDeviceScripts)
#include "test_devicescripts.moc"
