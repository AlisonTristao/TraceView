#include <QAbstractButton>
#include <QApplication>
#include <QCloseEvent>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QtTest>

#include <memory>

#include "core/mainwindow.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "ota/otadevicepanel.h"
#include "preferences/appsettings.h"

using namespace traceview;

// Closing the main window, or a TraceKit panel in it, with that panel open and
// with a firmware install running in it.
class TestMainWindowClose : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void theWindowGoesAwayWithATraceKitPanelOpen();
    void closingDuringAnInstallAsksOnce();

private:
    static TraceKitDialog* openPanel(MainWindow& window);

    QTemporaryDir m_settingsDir;
};

void TestMainWindowClose::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_settingsDir.isValid());
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_mainwindowclose");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    AppSettings::instance().setUpdateAutoCheckEnabled(false);
    QApplication::setQuitOnLastWindowClosed(false);
}

TraceKitDialog* TestMainWindowClose::openPanel(MainWindow& window) {
    auto* grid = window.findChild<DevicesGrid*>();
    Device device;
    device.name = QStringLiteral("bancada");
    device.peerPassword = QStringLiteral("secret");
    emit grid->toolsRequested(grid->addDevice(device));
    return window.findChild<TraceKitDialog*>();
}

void TestMainWindowClose::theWindowGoesAwayWithATraceKitPanelOpen() {
    auto window = std::make_unique<MainWindow>();
    window->show();
    QPointer<TraceKitDialog> dialog = openPanel(*window);
    QVERIFY(dialog != nullptr);
    window.reset();
    QVERIFY(dialog.isNull());
}

void TestMainWindowClose::closingDuringAnInstallAsksOnce() {
    MainWindow window;
    window.show();
    QPointer<TraceKitDialog> dialog = openPanel(window);
    QVERIFY(dialog != nullptr);
    auto* panel = dialog->findChild<OtaDevicePanel*>();
    QVERIFY(panel != nullptr);

    QTemporaryFile image;
    QVERIFY(image.open());
    image.write(QByteArray(1, char(0xE9)) + QByteArray(100, 'x'));
    image.close();
    Device device = window.findChild<DevicesGrid*>()->devices().constFirst();
    device.connected = true;
    device.otaAddress = QStringLiteral("192.0.2.1");
    panel->setDevice(device);
    panel->setFile(image.fileName());
    for (QPushButton* button : panel->findChildren<QPushButton*>()) {
        if (button->text() == QStringLiteral("Restart and install")) button->click();
    }
    QVERIFY(panel->installing());

    int asked = 0;
    QString press = QStringLiteral("Keep installing");
    QTimer answers;
    connect(&answers, &QTimer::timeout, this, [&] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) return;
        // The added device left the project unsaved: that question is not ours.
        if (QAbstractButton* discard = box->button(QMessageBox::Discard)) {
            discard->click();
            return;
        }
        ++asked;
        for (QAbstractButton* button : box->buttons()) {
            if (button->text() == press) {
                button->click();
                return;
            }
        }
        box->reject();
    });
    answers.start(10);

    QVERIFY(!dialog->close());
    QCOMPARE(asked, 1);
    QVERIFY(!window.close());
    QCOMPARE(asked, 2);
    QVERIFY(panel->installing());

    // One answer closes the window, and the panel does not hold it back.
    press = QStringLiteral("Stop and close");
    QCloseEvent event;
    QCoreApplication::sendEvent(&window, &event);
    QVERIFY(event.isAccepted());
    QCOMPARE(asked, 3);
    dialog->close();
    QCOMPARE(asked, 3);
}

QTEST_MAIN(TestMainWindowClose)
#include "test_mainwindowclose.moc"
