// DiagramScriptRuntime, one device's JavaScript engine: what is left running
// after a script that fails.

#include <QSignalSpy>
#include <QtTest>

#include "diagram/diagramscriptruntime.h"

using namespace traceview;

class TestScriptRuntime : public QObject {
    Q_OBJECT

private slots:
    void failedScriptLeavesNothingRunning();
    void unchangedScriptIsNotRestarted();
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

QTEST_MAIN(TestScriptRuntime)
#include "test_scriptruntime.moc"
