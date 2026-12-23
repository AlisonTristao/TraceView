#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QtTest>

#include "devices/tracekitdialog.h"

using namespace traceview;

namespace {

// A device's settings behind the dialog's Runner. Answers `cfg -set` only when
// told to, the way a real one takes its time.
class FakeDevice {
public:
    QVector<QJsonObject> settings;
    QStringList sets;                               // the `cfg -set` lines, in order
    QVector<TraceKitDialog::ResultFn> unanswered;  // their callbacks

    TraceKitDialog::Runner runner() {
        return [this](const QString& line, TraceKitDialog::ResultFn done) {
            if (line.startsWith(QLatin1String("cfg -json "))) {
                QJsonObject decl = settings.value(line.mid(10).toInt());
                decl["count"] = int(settings.size());
                done(true, QString::fromUtf8(QJsonDocument(decl).toJson(QJsonDocument::Compact)));
            } else if (line.startsWith(QLatin1String("cfg -set "))) {
                sets << line;
                unanswered << done;
            } else {
                done(true, QStringLiteral("{}"));
            }
        };
    }
    void answer(bool ok = true) { unanswered.takeFirst()(ok, QStringLiteral("saved")); }
};

QJsonObject number(const char* name, const char* type, double value, double max) {
    return {{"name", name}, {"type", type}, {"value", value}, {"default", value}, {"min", 0}, {"max", max}};
}

QPushButton* button(QWidget* parent, const QString& text) {
    for (QPushButton* candidate : parent->findChildren<QPushButton*>()) {
        if (candidate->text() == text) return candidate;
    }
    return nullptr;
}

Device robot() {
    Device device;
    device.id = QStringLiteral("dev-1");
    device.name = QStringLiteral("bancada");
    return device;
}

}  // namespace

class TestTraceKitDialog : public QObject {
    Q_OBJECT

private slots:
    void aReconnectWhileApplyingEndsTheApply();
    void theTableIsLockedWhileApplying();
    void valuesAreWrittenExactly();
    void wideNumbersAreShownAndSentInFull();
    void theCloseGuardHoldsEveryWayOut();
};

void TestTraceKitDialog::aReconnectWhileApplyingEndsTheApply() {
    FakeDevice device;
    device.settings = {number("a", "u8", 1, 200), number("b", "u8", 2, 200)};
    TraceKitDialog dialog(robot(), device.runner());
    dialog.setConnected(true);
    const auto spins = dialog.findChildren<QSpinBox*>();
    QCOMPARE(spins.size(), 2);
    for (QSpinBox* spin : spins) spin->setValue(100);
    button(&dialog, QStringLiteral("Apply"))->click();
    QCOMPARE(device.sets, QStringList{QStringLiteral("cfg -set a, 100")});

    // The connection blinks, and the device comes back declaring one setting.
    dialog.setConnected(false);
    device.settings.removeLast();
    dialog.setConnected(true);
    device.answer(false);
    QCOMPARE(device.sets.size(), 1);  // the rest is not sent into the new table
    QVERIFY(button(&dialog, QStringLiteral("Apply"))->isEnabled());
    QVERIFY(dialog.findChild<QTableWidget*>()->isEnabled());

    // And the new table works.
    auto* table = dialog.findChild<QTableWidget*>();
    qobject_cast<QSpinBox*>(table->cellWidget(0, 1))->setValue(50);
    button(&dialog, QStringLiteral("Apply"))->click();
    QCOMPARE(device.sets.last(), QStringLiteral("cfg -set a, 50"));
}

void TestTraceKitDialog::theTableIsLockedWhileApplying() {
    FakeDevice device;
    device.settings = {number("a", "u8", 1, 200), number("b", "u8", 2, 200)};
    TraceKitDialog dialog(robot(), device.runner());
    dialog.setConnected(true);
    const auto spins = dialog.findChildren<QSpinBox*>();
    for (QSpinBox* spin : spins) spin->setValue(100);
    button(&dialog, QStringLiteral("Apply"))->click();
    QVERIFY(!dialog.findChild<QTableWidget*>()->isEnabled());
    QWidget* settingsPage = button(&dialog, QStringLiteral("Apply"))->parentWidget();
    QVERIFY(!button(settingsPage, QStringLiteral("Reload"))->isEnabled());
    QVERIFY(!button(&dialog, QStringLiteral("Apply"))->isEnabled());

    device.answer();
    device.answer();
    QCOMPARE(device.sets,
             (QStringList{QStringLiteral("cfg -set a, 100"), QStringLiteral("cfg -set b, 100")}));
    QVERIFY(dialog.findChild<QTableWidget*>()->isEnabled());
    QVERIFY(button(&dialog, QStringLiteral("Apply"))->isEnabled());

    // Both were kept by the device: nothing is left to send.
    button(&dialog, QStringLiteral("Apply"))->click();
    QCOMPARE(device.sets.size(), 2);
}

void TestTraceKitDialog::valuesAreWrittenExactly() {
    QCOMPARE(traceKitValueText(1234567890), QStringLiteral("1234567890"));
    QCOMPARE(traceKitValueText(4294967295.0), QStringLiteral("4294967295"));
    QCOMPARE(traceKitValueText(-2147483648.0), QStringLiteral("-2147483648"));
    QCOMPARE(traceKitValueText(16777216.0), QStringLiteral("16777216"));
    QCOMPARE(traceKitValueText(0), QStringLiteral("0"));
    QCOMPARE(traceKitValueText(0.1), QStringLiteral("0.1"));
    QCOMPARE(traceKitValueText(true), QStringLiteral("true"));
    QCOMPARE(traceKitValueText(QStringLiteral("abc")), QStringLiteral("abc"));
    for (const double value : {0.1234567890123, double(3.1415927f), 1e-7, 123456.789, 1e300, -2.5e-3}) {
        QCOMPARE(traceKitValueText(value).toDouble(), value);
    }
}

void TestTraceKitDialog::wideNumbersAreShownAndSentInFull() {
    FakeDevice device;
    device.settings = {number("wide", "u32", 1234567890, 4294967295.0),
                       number("gain", "f32", 1, 1000000)};
    TraceKitDialog dialog(robot(), device.runner());
    dialog.setConnected(true);
    QStringList texts;
    for (const QLineEdit* line : dialog.findChildren<QLineEdit*>()) texts << line->text();
    QVERIFY2(texts.contains(QStringLiteral("1234567890")), qPrintable(texts.join(QLatin1Char('|'))));
    dialog.findChild<QDoubleSpinBox*>()->setValue(123456.789);
    button(&dialog, QStringLiteral("Apply"))->click();
    QCOMPARE(device.sets, QStringList{QStringLiteral("cfg -set gain, 123456.789")});
}

void TestTraceKitDialog::theCloseGuardHoldsEveryWayOut() {
    FakeDevice device;
    TraceKitDialog dialog(robot(), device.runner());
    bool mayClose = false;
    int asked = 0;
    dialog.setCloseGuard([&] {
        ++asked;
        return mayClose;
    });
    dialog.show();
    button(&dialog, QStringLiteral("Close"))->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(!dialog.close());  // the window's own close button
    QVERIFY(dialog.isVisible());
    QCOMPARE(asked, 2);
    mayClose = true;
    QVERIFY(dialog.close());
    QVERIFY(!dialog.isVisible());
}

QTEST_MAIN(TestTraceKitDialog)
#include "test_tracekitdialog.moc"
