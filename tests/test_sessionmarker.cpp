#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include "crash/sessionmarker.h"

using namespace traceview;

namespace {

class TestSessionMarker : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanRunIsNotACrash();
    void missingEndIsACrash();
    void updateQuitIsNotACrash();
    void failedUpdateIsReported();
    void finishedUpdateIsNotReported();
    void updateThatEndsTheAppIsNotACrash();
    void crashBeforeTheUpdateIsStillReported();
    void endTwiceIsSafe();
};

void TestSessionMarker::initTestCase() {
    QCoreApplication::setApplicationVersion(QStringLiteral("4.19.0"));
}

void TestSessionMarker::cleanRunIsNotACrash() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionMarker first(dir.path());
    first.begin();
    QVERIFY(QFile::exists(first.markerFilePath()));
    first.end();
    QVERIFY(!QFile::exists(first.markerFilePath()));

    SessionMarker second(dir.path());
    second.begin();
    QVERIFY(!second.previousSessionCrashed());
    second.end();
}

void TestSessionMarker::missingEndIsACrash() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionMarker first(dir.path());
    first.begin();

    SessionMarker second(dir.path());
    second.begin();
    QVERIFY(second.previousSessionCrashed());
    QCOMPARE(second.previousSession().version, first.currentSession().version);
    QCOMPARE(second.previousSession().logFilePath, first.currentSession().logFilePath);
    QCOMPARE(second.previousSession().crashDir, first.currentSession().crashDir);
    second.end();
}

void TestSessionMarker::updateQuitIsNotACrash() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionMarker first(dir.path());
    first.begin();
    first.markUpdating(QStringLiteral("4.18.0"));
    first.end();

    SessionMarker second(dir.path());
    second.begin();
    QVERIFY(!second.previousSessionCrashed());
    QCOMPARE(second.previousSession().updatedFrom, QStringLiteral("4.18.0"));
    second.end();

    SessionMarker third(dir.path());
    third.begin();
    QVERIFY(third.previousSession().updatedFrom.isEmpty());
    third.end();
}

// Quit to install 4.20.0, but the next run is still 4.19.0.
void TestSessionMarker::failedUpdateIsReported() {
    QTemporaryDir dir;
    SessionMarker first(dir.path());
    first.begin();
    first.markUpdating(QStringLiteral("4.19.0"), QStringLiteral("4.20.0"));
    first.end();

    SessionMarker second(dir.path());
    second.begin();
    QCOMPARE(second.failedUpdateVersion(), QStringLiteral("4.20.0"));
    QVERIFY(second.previousSession().updatedFrom.isEmpty());
    QVERIFY(!second.previousSessionCrashed());
    second.end();

    // Said once only.
    SessionMarker third(dir.path());
    third.begin();
    QVERIFY(third.failedUpdateVersion().isEmpty());
    third.end();
}

void TestSessionMarker::finishedUpdateIsNotReported() {
    QTemporaryDir dir;
    SessionMarker first(dir.path());
    first.begin();
    first.markUpdating(QStringLiteral("4.18.0"), QStringLiteral("4.19.0"));
    first.end();

    SessionMarker second(dir.path());
    second.begin();
    QVERIFY(second.failedUpdateVersion().isEmpty());
    QCOMPARE(second.previousSession().updatedFrom, QStringLiteral("4.18.0"));
    second.end();
}

// Android's installer ends the app, so end() never runs.
void TestSessionMarker::updateThatEndsTheAppIsNotACrash() {
    QTemporaryDir dir;
    SessionMarker first(dir.path());
    first.begin();
    first.markUpdating(QStringLiteral("4.19.0"), QStringLiteral("4.20.0"));

    QCoreApplication::setApplicationVersion(QStringLiteral("4.20.0"));
    SessionMarker second(dir.path());
    second.begin();
    QCoreApplication::setApplicationVersion(QStringLiteral("4.19.0"));
    QVERIFY(!second.previousSessionCrashed());
    QVERIFY(second.failedUpdateVersion().isEmpty());
    QCOMPARE(second.previousSession().updatedFrom, QStringLiteral("4.19.0"));
}

void TestSessionMarker::crashBeforeTheUpdateIsStillReported() {
    // The installer was cancelled and the old version crashed later.
    {
        QTemporaryDir dir;
        SessionMarker first(dir.path());
        first.begin();
        first.markUpdating(QStringLiteral("4.19.0"), QStringLiteral("4.20.0"));
        SessionMarker second(dir.path());
        second.begin();
        QVERIFY(second.previousSessionCrashed());
        QCOMPARE(second.failedUpdateVersion(), QStringLiteral("4.20.0"));
    }
    // Another window crashed; this one quit normally to update.
    {
        QTemporaryDir dir;
        SessionMarker first(dir.path());
        first.begin();
        first.markUpdating(QStringLiteral("4.19.0"), QStringLiteral("4.20.0"));
        first.end();
        QFile other(dir.filePath("session-999999999.running"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write(R"({"version": "4.19.0", "pid": 999999999})");
        other.close();
        QCoreApplication::setApplicationVersion(QStringLiteral("4.20.0"));
        SessionMarker second(dir.path());
        second.begin();
        QCoreApplication::setApplicationVersion(QStringLiteral("4.19.0"));
        QVERIFY(second.previousSessionCrashed());
    }
}

void TestSessionMarker::endTwiceIsSafe() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    SessionMarker marker(dir.path());
    marker.begin();
    marker.end();
    marker.end();
    QVERIFY(!QFile::exists(marker.markerFilePath()));
}

}  // namespace

QTEST_MAIN(TestSessionMarker)
#include "test_sessionmarker.moc"
