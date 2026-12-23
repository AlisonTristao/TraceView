#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>

#include "crash/crashhandler.h"
#include "crash/crashreport.h"

using namespace traceview;

namespace {

bool writeFile(const QString& path, const QByteArray& data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

// A fake crashed run: 500-line log plus a crash dir holding stack.txt.
struct Fixture {
    QTemporaryDir dir;
    SessionInfo info;

    Fixture() {
        QByteArray log;
        for (int i = 1; i <= 500; ++i) {
            log += "line " + QByteArray::number(i) + "\n";
        }
        info.logFilePath = dir.filePath(QStringLiteral("app.log"));
        writeFile(info.logFilePath, log);
        info.crashDir = dir.filePath(QStringLiteral("crash"));
        QDir().mkpath(info.crashDir);
        writeFile(QDir(info.crashDir).filePath(CrashHandler::stackFileName()),
                  "frame0\nframe1\n");
        info.version = QStringLiteral("1.2.3");
        info.startedAt = QDateTime(QDate(2026, 11, 25), QTime(10, 0, 0));
    }
};

class TestCrashReport : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void crashedSessionLoadsTailAndStack();
    void textHasTheSections();
    void saveCreatesFiles();
    void failedUpdateCarriesTheUpdateLog();
    void missingLogGivesEmptyTail();
    void issueUrlEncodesVersion();
    void issueUrlCarriesTheReport();
    void issueUrlStaysShort();
    void masksUserNames();
};

void TestCrashReport::initTestCase() {
    QCoreApplication::setApplicationVersion(QStringLiteral("9.8.7"));
}

void TestCrashReport::crashedSessionLoadsTailAndStack() {
    Fixture f;
    const CrashReport r = CrashReport::fromCrashedSession(f.info);
    QVERIFY(r.crashed);
    QCOMPARE(r.appVersion, QStringLiteral("1.2.3"));
    QCOMPARE(r.logTail.size(), CrashReport::kLogTailLines);
    QCOMPARE(r.logTail.last(), QStringLiteral("line 500"));
    QCOMPARE(r.logTail.first(), QStringLiteral("line 301"));
    QVERIFY(r.stackTrace.contains(QStringLiteral("frame1")));
    QVERIFY(r.dumpFilePath.isEmpty());
}

void TestCrashReport::textHasTheSections() {
    Fixture f;
    CrashReport r = CrashReport::fromCrashedSession(f.info);
    r.userDescription = QStringLiteral("opened a workspace");
    const QString text = r.toText();
    QVERIFY(text.contains(QStringLiteral("1.2.3")));
    QVERIFY(text.contains(QStringLiteral("Stack trace")));
    QVERIFY(text.contains(QStringLiteral("opened a workspace")));
    QVERIFY(text.contains(QStringLiteral("line 500")));
}

void TestCrashReport::saveCreatesFiles() {
    Fixture f;
    const CrashReport r = CrashReport::fromCrashedSession(f.info);
    QTemporaryDir out;
    QString error;
    const QString folder = r.saveToFolder(out.path(), &error);
    QVERIFY2(!folder.isEmpty(), qPrintable(error));
    QVERIFY(QFile::exists(QDir(folder).filePath(QStringLiteral("report.txt"))));
    QVERIFY(QFile::exists(QDir(folder).filePath(QStringLiteral("traceview.log"))));
}

void TestCrashReport::failedUpdateCarriesTheUpdateLog() {
    Fixture f;
    const QString updateLog = f.dir.filePath(QStringLiteral("update.log"));
    writeFile(updateLog, "the installer did not start: denied\n");
    qputenv("TRACEVIEW_UPDATE_LOG", updateLog.toUtf8());
    const CrashReport r = CrashReport::fromFailedUpdate(f.info, QStringLiteral("not completed"));
    qunsetenv("TRACEVIEW_UPDATE_LOG");
    const QString text = r.toText();
    QVERIFY(text.contains(QStringLiteral("Update problem: not completed")));
    QVERIFY(text.contains(QStringLiteral("the installer did not start: denied")));
    QVERIFY(r.issueUrl().contains(QStringLiteral("Update%20problem")));
    QTemporaryDir out;
    const QString folder = r.saveToFolder(out.path());
    QVERIFY(QFile::exists(QDir(folder).filePath(QStringLiteral("update.log"))));
}

void TestCrashReport::missingLogGivesEmptyTail() {
    QVERIFY(CrashReport::readTail(QStringLiteral("/no/such/file.log"), 10).isEmpty());
}

void TestCrashReport::issueUrlEncodesVersion() {
    CrashReport r;
    r.crashed = true;
    r.appVersion = QStringLiteral("1.2.3");
    QVERIFY(r.issueUrl().contains(QStringLiteral("Crash%20in%20v1.2.3")));
    QVERIFY(r.issueUrl().contains(QStringLiteral("&labels=bug&body=")));
    r.crashed = false;
    QVERIFY(r.issueUrl().contains(QStringLiteral("Bug%20report%20v1.2.3")));
}

void TestCrashReport::issueUrlCarriesTheReport() {
    Fixture f;
    CrashReport r = CrashReport::fromCurrentSession(f.info);
    r.userDescription = QString::fromUtf8("n\xC3\xA3o abriu & fechou #1 100% + a=b");
    r.updateProblem = QStringLiteral("not completed");
    r.updateLogTail = {QStringLiteral("the installer did not start")};
    const QUrl url(r.issueUrl());
    QVERIFY(url.isValid());
    const QString body = QUrlQuery(url).queryItemValue("body", QUrl::FullyDecoded);
    QVERIFY(body.contains(r.userDescription));
    QVERIFY(body.contains(QStringLiteral("9.8.7")));
    QVERIFY(body.contains(QStringLiteral("the installer did not start")));
    QVERIFY(body.contains(QStringLiteral("line 500")));  // the newest log line
    QVERIFY(body.trimmed().endsWith(QStringLiteral("```")));
}

void TestCrashReport::issueUrlStaysShort() {
    Fixture f;
    CrashReport r = CrashReport::fromCrashedSession(f.info);
    r.userDescription = QString(5000, QChar(0x4E2D));  // 9 characters each once encoded
    r.stackTrace = QStringLiteral("frame with a long name\n").repeated(500);
    r.updateLogTail = QStringList(60, QString(300, QLatin1Char('x')));
    QVERIFY(QUrl(r.issueUrl()).toEncoded().size() <= 4000);
    const QString body = QUrlQuery(QUrl(r.issueUrl())).queryItemValue("body", QUrl::FullyDecoded);
    QVERIFY(body.contains(QStringLiteral("frame with")));
    QVERIFY(body.contains(QStringLiteral("line 500")));
}

void TestCrashReport::masksUserNames() {
    const auto mask = &CrashReport::maskUserName;
    QCOMPARE(mask("C:\\Users\\Ana Silva\\AppData\\x.exe"), QString("C:\\Users\\[user]\\AppData\\x.exe"));
    QCOMPARE(mask("\"C:\\\\Users\\\\ana\\\\x\""), QString("\"C:\\\\Users\\\\[user]\\\\x\""));
    QCOMPARE(mask("C:/Users/ana/a and /home/bia/b"), QString("C:/Users/[user]/a and /home/[user]/b"));
    QCOMPARE(mask("/Users/ana/Library"), QString("/Users/[user]/Library"));
    QCOMPARE(mask("/home/" + QDir::home().dirName() + " is full"), QString("/home/[user] is full"));
    QCOMPARE(mask("opened C:/data/log.txt"), QString("opened C:/data/log.txt"));
}

}  // namespace

QTEST_GUILESS_MAIN(TestCrashReport)
#include "test_crashreport.moc"
