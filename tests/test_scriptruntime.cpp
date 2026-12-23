// DiagramScriptRuntime, one device's JavaScript engine: what is left running
// after a script that fails, and that no script can freeze the app.

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>

#include "diagram/diagramscriptruntime.h"

using namespace traceview;

class TestScriptRuntime : public QObject {
    Q_OBJECT

private slots:
    void failedScriptLeavesNothingRunning();
    void unchangedScriptIsNotRestarted();
    void endlessLoopIsStopped_data();
    void endlessLoopIsStopped();
    void timersAreLimited();
};

void TestScriptRuntime::failedScriptLeavesNothingRunning() {
    DiagramScriptRuntime runtime;
    QSignalSpy commands(&runtime, &DiagramScriptRuntime::sendCommandRequested);
    // The function is hoisted and the timer started before the last line throws.
    QVERIFY(!runtime.setScript(QStringLiteral("function onTerminal(t) { device.sendCommand(t); }\n"
                                              "device.setInterval(() => device.sendCommand('tick'), 20);\n"
                                              "nothing.here();")));
    runtime.handleTerminal(QStringLiteral("hello"));
    QTest::qWait(150);
    QCOMPARE(commands.count(), 0);
}

void TestScriptRuntime::unchangedScriptIsNotRestarted() {
    DiagramScriptRuntime runtime;
    const QString script = QStringLiteral("device.log('started');");
    runtime.syncScript(script);
    runtime.syncScript(script);
    QCOMPARE(runtime.recentLog(), QStringList{QStringLiteral("started")});
    runtime.syncScript(QString());
    QCOMPARE(runtime.script(), QString());
}

void TestScriptRuntime::endlessLoopIsStopped_data() {
    QTest::addColumn<QString>("script");
    QTest::newRow("while evaluating") << "while (true) {}";
    QTest::newRow("in a callback") << "function onTerminal(t) { for (;;) { try { t += 1; t = ''; } "
                                      "catch (e) {} } }";
    QTest::newRow("in a timer") << "device.setInterval(() => { while (true) {} }, 10);";
}

void TestScriptRuntime::endlessLoopIsStopped() {
    QFETCH(QString, script);
    DiagramScriptRuntime runtime;
    QSignalSpy errors(&runtime, &DiagramScriptRuntime::errorOccurred);
    QElapsedTimer clock;
    clock.start();
    runtime.setScript(script);
    runtime.handleTerminal(QStringLiteral("go"));
    QTRY_COMPARE(errors.count(), 1);
    QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
    // Stopped for good, and the next script starts normally.
    QVERIFY(!runtime.isRunning());
    runtime.handleTerminal(QStringLiteral("again"));
    QTest::qWait(50);
    QCOMPARE(errors.count(), 1);
    QVERIFY(runtime.setScript(QStringLiteral("device.log('fine');")));
    QCOMPARE(runtime.recentLog().last(), QStringLiteral("fine"));
}

void TestScriptRuntime::timersAreLimited() {
    DiagramScriptRuntime runtime;
    QVERIFY(runtime.setScript(QStringLiteral(
        "var ids = []; for (let i = 0; i < 1000; ++i) ids.push(device.setInterval(() => {}, 60000));\n"
        "device.log('' + ids.filter(id => id > 0).length);")));
    QCOMPARE(runtime.recentLog().last(), QStringLiteral("64"));

    QVERIFY(runtime.setScript(
        QStringLiteral("var n = 0; device.setInterval(() => { ++n; }, 0);\n"
                       "function onTerminal(t) { device.log('' + n); }")));
    QTest::qWait(300);
    runtime.handleTerminal(QString());
    const int ticks = runtime.recentLog().last().toInt();
    QVERIFY2(ticks > 0 && ticks <= 40, qPrintable(QString::number(ticks)));
}

QTEST_MAIN(TestScriptRuntime)
#include "test_scriptruntime.moc"
