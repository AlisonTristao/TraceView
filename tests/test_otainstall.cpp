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
        if (dialog == nullptr) return;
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

QTEST_MAIN(TestOtaInstall)
#include "test_otainstall.moc"
