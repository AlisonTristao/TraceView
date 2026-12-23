#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTimer>
#include <QTranslator>
#include <QtTest>

#include <functional>
#include <memory>

#include "fakerecovery.h"
#include "ota/otadevicepanel.h"
#include "ota/otatab.h"

using traceview::Device;
using traceview::DeviceInfoRecord;
using traceview::OtaDevicePanel;
using traceview::OtaTab;

namespace {

const QString kId = QStringLiteral("dev-1");
constexpr int kSettleMs = 12000;

// Answers the modal dialogs a flow opens: types `password` into a prompt and
// presses the accept (or only) button of the others. `whileOpen` runs once,
// with the first dialog still open.
class DialogDriver : public QObject {
public:
    bool enabled = true;
    int prompts = 0;
    QStringList messages;
    std::function<void()> whileOpen;

    DialogDriver() {
        connect(&m_timer, &QTimer::timeout, this, &DialogDriver::answer);
        m_timer.start(10);
    }

private:
    void answer() {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog == nullptr || !enabled) return;
        if (whileOpen) std::exchange(whileOpen, nullptr)();
        if (auto* input = qobject_cast<QInputDialog*>(dialog)) {
            ++prompts;
            input->setTextValue(QStringLiteral("secret"));
            input->accept();
            return;
        }
        if (auto* box = qobject_cast<QMessageBox*>(dialog)) {
            messages << box->text();
            for (QAbstractButton* button : box->buttons()) {
                if (box->buttonRole(button) == QMessageBox::AcceptRole) {
                    button->click();
                    return;
                }
            }
        }
        dialog->accept();
    }

    QTimer m_timer;
};

Device connectedDevice(const QString& endpoint) {
    Device device;
    device.id = kId;
    device.name = QStringLiteral("bancada");
    device.connected = true;
    device.transportType = traceview::TransportType::Ble;
    DeviceInfoRecord record;
    record.key = QStringLiteral("ota_endpoint");
    record.value = endpoint;
    device.reportedInfo = {record};
    return device;
}

// The same device after `btp -recovery`: the session ended, and what the
// device had reported went with it.
Device disconnectedDevice() {
    Device device = connectedDevice(QString());
    device.connected = false;
    device.reportedInfo.clear();
    return device;
}

QPushButton* button(const QWidget* parent, const QString& text) {
    for (QPushButton* candidate : parent->findChildren<QPushButton*>()) {
        if (candidate->text() == text) return candidate;
    }
    return nullptr;
}

QByteArray image() {
    return QByteArray(1, char(0xE9)) + QByteArray(4000, 'x');
}

// A catalog in which no OTA message keeps its English words.
class OtherLanguage : public QTranslator {
public:
    QString translate(const char* context, const char*, const char*, int) const override {
        return qstrcmp(context, "traceview::OtaClient") == 0 ? QStringLiteral("xyz %1") : QString();
    }
    bool isEmpty() const override { return false; }
};

}  // namespace

class TestOtaInstall : public QObject {
    Q_OBJECT

private slots:
    void aWrongPasswordIsAskedAgainInAnyLanguage();
    void cancelFreesTheRowWhileRestartingAndWhileUploading();
    void theAddressOutlivesTheConnection();
    void aTabUploadFollowsTheDeviceIntoItsRecovery();
    void aPanelInstallFollowsTheDeviceIntoItsRecovery();
    void aRestartWithoutAnAddressStillEnds();
    void devicesMayChangeBehindAnUploadDialog();
    void aRefusedUploadMayOutliveItsRow();
    void theRecoveryMayLeaveBehindAnInstallDialog();
    void aFileRebuiltAfterBeingChosenIsReadAgain();
};

void TestOtaInstall::aWrongPasswordIsAskedAgainInAnyLanguage() {
    OtherLanguage language;
    QCoreApplication::installTranslator(&language);
    FakeRecovery recovery;
    recovery.refuseSignature = true;
    DialogDriver driver;
    QTemporaryFile file;
    const QString path = writeImage(file, image());

    OtaTab tab;
    tab.setKeyProvider([](const QString&) { return testKey(); });
    tab.setDevices({connectedDevice(recovery.address())});
    tab.show();
    tab.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(recovery.count("/status") > 0, kSettleMs);
    QTest::qWait(100);
    for (int attempt = 1; attempt <= 2; ++attempt) {
        tab.uploadFile(kId, path);
        QTRY_COMPARE_WITH_TIMEOUT(driver.messages.size(), attempt, kSettleMs);
        QCOMPARE(driver.prompts, attempt);
    }
}

void TestOtaInstall::cancelFreesTheRowWhileRestartingAndWhileUploading() {
    FakeRecovery recovery;
    recovery.inRecovery = false;
    recovery.stallUpdate = true;
    DialogDriver driver;
    QTemporaryFile file;
    const QString path = writeImage(file, image());

    OtaTab tab;
    tab.setKeyProvider([](const QString&) { return testKey(); });
    tab.setDevices({connectedDevice(recovery.address())});
    tab.show();
    tab.setActive(true);
    QVERIFY(button(&tab, QStringLiteral("Cancel")) != nullptr);
    QVERIFY(!button(&tab, QStringLiteral("Cancel"))->isVisible());

    tab.uploadFile(kId, path);  // sends `btp -recovery` and waits
    QVERIFY(button(&tab, QStringLiteral("Cancel"))->isVisible());
    button(&tab, QStringLiteral("Cancel"))->click();
    QVERIFY(!button(&tab, QStringLiteral("Cancel"))->isVisible());

    recovery.inRecovery = true;
    tab.uploadFile(kId, path);
    QTRY_COMPARE_WITH_TIMEOUT(recovery.count("/update"), 1, kSettleMs);
    button(&tab, QStringLiteral("Cancel"))->click();
    QVERIFY(!button(&tab, QStringLiteral("Cancel"))->isVisible());
}

void TestOtaInstall::theAddressOutlivesTheConnection() {
    Device device = connectedDevice(QStringLiteral("bancada.local"));
    QCOMPARE(otaAddressFor(device), QStringLiteral("bancada.local"));
    const QString last = reportedOtaEndpoint(device);
    QCOMPARE(last, QStringLiteral("bancada.local"));

    // The connection is gone, and what the device reported with it.
    device.connected = false;
    device.reportedInfo.clear();
    QCOMPARE(reportedOtaEndpoint(device), QString());
    QCOMPARE(otaAddressFor(device), QString());
    QCOMPARE(otaAddressFor(device, last), QStringLiteral("bancada.local"));

    device.recoveryAddress = QStringLiteral("10.0.0.7");
    QCOMPARE(otaAddressFor(device, last), QStringLiteral("10.0.0.7"));
    device.tcpHost = QStringLiteral("10.0.0.8");
    QCOMPARE(otaAddressFor(device, last), QStringLiteral("10.0.0.7"));  // not a TCP device
    device.transportType = traceview::TransportType::Tcp;
    QCOMPARE(otaAddressFor(device, last), QStringLiteral("10.0.0.8"));
    device.otaAddress = QStringLiteral(" 10.0.0.9 ");
    QCOMPARE(otaAddressFor(device, last), QStringLiteral("10.0.0.9"));
}

void TestOtaInstall::aTabUploadFollowsTheDeviceIntoItsRecovery() {
    FakeRecovery recovery;
    recovery.inRecovery = false;
    DialogDriver driver;
    QTemporaryFile file;
    OtaTab tab;
    tab.setKeyProvider([](const QString&) { return testKey(); });
    tab.setDevices({connectedDevice(recovery.address())});
    tab.show();
    tab.setActive(true);
    connect(&tab, &OtaTab::recoveryRequested, &tab, [&] {
        tab.updateDevice(disconnectedDevice());
        recovery.inRecovery = true;
    });
    tab.uploadFile(kId, writeImage(file, image()));
    QTRY_COMPARE_WITH_TIMEOUT(recovery.count("/update"), 1, kSettleMs);
}

void TestOtaInstall::aPanelInstallFollowsTheDeviceIntoItsRecovery() {
    FakeRecovery recovery;
    recovery.inRecovery = false;
    DialogDriver driver;
    QTemporaryFile file;
    OtaDevicePanel panel(connectedDevice(recovery.address()));
    panel.setKeyProvider([](const QString&) { return testKey(); });
    panel.show();
    connect(&panel, &OtaDevicePanel::recoveryRequested, &panel, [&] {
        panel.setDevice(disconnectedDevice());
        recovery.inRecovery = true;
    });
    panel.setFile(writeImage(file, image()));
    button(&panel, QStringLiteral("Restart and install"))->click();
    QTRY_COMPARE_WITH_TIMEOUT(recovery.count("/update"), 1, kSettleMs);
}

void TestOtaInstall::aRestartWithoutAnAddressStillEnds() {
    // No address at all: nothing is polled, so no answer ever comes to carry
    // the row to its deadline.
    DialogDriver driver;
    QTemporaryFile file;
    Device device = connectedDevice(QString());
    device.peerPassword = QStringLiteral("secret");
    OtaTab tab;
    tab.setKeyProvider([](const QString&) { return testKey(); });
    tab.setRecoveryWait(200);
    tab.setDevices({device});
    tab.show();
    tab.setActive(true);
    tab.uploadFile(kId, writeImage(file, image()));
    QCOMPARE(driver.messages.size(), 1);  // the confirmation
    QVERIFY(button(&tab, QStringLiteral("Cancel"))->isVisible());
    QTRY_COMPARE_WITH_TIMEOUT(driver.messages.size(), 2, kSettleMs);
    QVERIFY(!button(&tab, QStringLiteral("Cancel"))->isVisible());
}

void TestOtaInstall::devicesMayChangeBehindAnUploadDialog() {
    DialogDriver driver;
    QTemporaryFile file;
    const QString path = writeImage(file, image());
    OtaTab tab;
    tab.setKeyProvider([](const QString&) { return testKey(); });
    QSignalSpy restarts(&tab, &OtaTab::recoveryRequested);
    Device device = connectedDevice(QStringLiteral("192.0.2.1"));

    // Removed behind the password prompt, then behind the confirmation.
    for (const QString& password : {QString(), QStringLiteral("secret")}) {
        device.peerPassword = password;
        tab.setDevices({device});
        driver.whileOpen = [&tab] { tab.setDevices({}); };
        tab.uploadFile(kId, path);
        QVERIFY(!driver.whileOpen);
    }
    QCOMPARE(restarts.count(), 0);

    // Replaced by a table where the row moved: the upload follows the device.
    Device other = device;
    other.id = QStringLiteral("dev-2");
    tab.setDevices({device});
    driver.whileOpen = [&] { tab.setDevices({other, device}); };
    tab.uploadFile(kId, path);
    QCOMPARE(restarts.count(), 1);
    QCOMPARE(restarts.at(0).at(0).toString(), kId);
}

void TestOtaInstall::aRefusedUploadMayOutliveItsRow() {
    // The image disappears during the restart: the recovery answers, the
    // upload is refused at once, and the project closes behind that warning.
    FakeRecovery recovery;
    recovery.inRecovery = false;
    DialogDriver driver;
    auto file = std::make_unique<QTemporaryFile>();
    const QString path = writeImage(*file, image());
    Device device = connectedDevice(recovery.address());
    device.peerPassword = QStringLiteral("secret");
    OtaTab tab;
    tab.setKeyProvider([](const QString&) { return testKey(); });
    tab.setDevices({device});
    tab.show();
    tab.setActive(true);
    tab.uploadFile(kId, path);
    QCOMPARE(driver.messages.size(), 1);
    file.reset();
    driver.whileOpen = [&tab] { tab.setDevices({}); };
    recovery.inRecovery = true;
    QTRY_COMPARE_WITH_TIMEOUT(driver.messages.size(), 2, kSettleMs);
    QTest::qWait(50);
    QCOMPARE(recovery.count("/update"), 0);
}

void TestOtaInstall::theRecoveryMayLeaveBehindAnInstallDialog() {
    // The recovery goes away while the "built for another chip" question is
    // open, so the status the install started from is dropped behind it.
    FakeRecovery recovery;
    DialogDriver driver;
    driver.enabled = false;
    QTemporaryFile file;
    QByteArray otherChip = image();
    otherChip[12] = char(5);  // esp32c3; the recovery is an esp32s3
    otherChip[13] = char(0);
    OtaDevicePanel panel(connectedDevice(recovery.address()));
    panel.setKeyProvider([](const QString&) { return testKey(); });
    panel.show();
    panel.setFile(writeImage(file, otherChip));
    QTRY_VERIFY_WITH_TIMEOUT(button(&panel, QStringLiteral("Install")) != nullptr, kSettleMs);
    recovery.inRecovery = false;
    QTimer::singleShot(2500, &driver, [&driver] { driver.enabled = true; });
    button(&panel, QStringLiteral("Install"))->click();
    QCOMPARE(driver.messages.size(), 1);
    QCOMPARE(driver.prompts, 1);  // the recovery it asked about wanted a signature
}

void TestOtaInstall::aFileRebuiltAfterBeingChosenIsReadAgain() {
    FakeRecovery recovery;
    recovery.inRecovery = false;
    DialogDriver driver;
    QTemporaryFile file;
    OtaDevicePanel panel(connectedDevice(recovery.address()));
    panel.setKeyProvider([](const QString&) { return testKey(); });
    QSignalSpy restarts(&panel, &OtaDevicePanel::recoveryRequested);
    panel.show();
    panel.setFile(writeImage(file, image()));
    QPushButton* install = button(&panel, QStringLiteral("Restart and install"));
    QVERIFY(install->isEnabled());

    // Rebuilt into something that is not an application image any more.
    QFile rebuilt(file.fileName());
    QVERIFY(rebuilt.open(QIODevice::WriteOnly));
    rebuilt.write(QByteArray(4000, 'x'));
    rebuilt.close();
    install->click();
    QCOMPARE(restarts.count(), 0);  // the device is left running its application
    QVERIFY(!install->isEnabled());
}

QTEST_MAIN(TestOtaInstall)
#include "test_otainstall.moc"
