#include <QtTest/QtTest>
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#include "updater/updatedownloader.h"
#include "updater/updateinstaller.h"

using namespace traceview;

class TestUpdateInstaller : public QObject {
    Q_OBJECT

    static QByteArray readAll(const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

private slots:
#if defined(Q_OS_WIN)
    void rejectsMissingInstaller() {
        QString reason;
        QVERIFY(!UpdateInstaller::install(QStringLiteral("missing.exe"), QString(), &reason));
        QVERIFY(!reason.isEmpty());
    }

    // Changed between the download's check and the click on "Install Now".
    void rejectsFileChangedAfterTheCheck() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString installer = dir.filePath("TraceView-setup.exe");
        QFile file(installer);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a program");
        file.close();
        const QString published = fileSha256(installer);
        QVERIFY(file.open(QIODevice::Append));
        file.write("!");
        file.close();
        // If it were accepted, the update script would open this program again:
        // make that copy quit instead of running the tests once more, forever.
        qputenv("TRACEVIEW_TEST_REOPENED_MARKER", dir.filePath("reopened").toUtf8());
        qputenv("TRACEVIEW_UPDATE_LOG", dir.filePath("update.log").toUtf8());
        QString reason;
        const bool changedAccepted = UpdateInstaller::install(installer, published, &reason);
        const bool noHashAccepted = UpdateInstaller::install(installer, QString(), nullptr);
        qunsetenv("TRACEVIEW_TEST_REOPENED_MARKER");
        qunsetenv("TRACEVIEW_UPDATE_LOG");
        QVERIFY(!changedAccepted);
        QVERIFY(!noHashAccepted);
        QVERIFY(!reason.isEmpty());
    }

    // The path goes through a PowerShell script: an accent or an apostrophe
    // in the user's folder must still reach the installer.
    void startsInstallerFromAwkwardPath() {
        QTemporaryDir dir(QDir::tempPath() + QString::fromUtf8("/Jo\xC3\xA3o d'Avila.XXXXXX"));
        QVERIFY(dir.isValid());
        const QString installer = dir.filePath("TraceView-setup.exe");
        const QString marker = dir.filePath("started");
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), installer));
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("TEMP", QDir::toNativeSeparators(dir.path()));
        environment.insert("TMP", QDir::toNativeSeparators(dir.path()));
        // The copy runs away from the DLLs deployed next to this executable.
        environment.insert("PATH", QDir::toNativeSeparators(QCoreApplication::applicationDirPath()) +
                                       ";" + environment.value("PATH"));
        environment.insert("TRACEVIEW_TEST_RESTART_MARKER", marker);
        const QString log = dir.filePath("update.log");
        environment.insert("TRACEVIEW_UPDATE_LOG", log);
        QProcess child;
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"--apply", installer});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitCode(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(marker), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(readAll(log).contains("finished with exit code 0"), 30000);
    }

    // What a refused UAC prompt looks like to the script: the reason is
    // logged and the version still installed is opened again.
    void logsInstallerThatCannotStart() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString installer = dir.filePath("broken.exe");
        QFile broken(installer);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("not a program");
        broken.close();
        const QString log = dir.filePath("update.log");
        const QString reopened = dir.filePath("reopened");
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("TEMP", QDir::toNativeSeparators(dir.path()));
        environment.insert("TMP", QDir::toNativeSeparators(dir.path()));
        environment.insert("TRACEVIEW_UPDATE_LOG", log);
        environment.insert("TRACEVIEW_TEST_REOPENED_MARKER", reopened);
        QProcess child;
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"--apply", installer});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitCode(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(reopened), 30000);
        QVERIFY(readAll(log).contains("the installer did not start"));
    }
#else
    void rejectsOutsideAppImage() {
        qunsetenv("APPIMAGE");
        QString reason;
        QVERIFY(!UpdateInstaller::install(QStringLiteral("missing.AppImage"), QString(), &reason));
        QVERIFY(!reason.isEmpty());
    }

    void rejectsInvalidDownloadWithoutChangingImage() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile old(dir.filePath("old.AppImage"));
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("original");
        old.close();
        QFile download(dir.filePath("download"));
        QVERIFY(download.open(QIODevice::WriteOnly));
        download.write("not an AppImage");
        download.close();
        qputenv("APPIMAGE", old.fileName().toUtf8());
        QString reason;
        QVERIFY(!UpdateInstaller::install(download.fileName(), fileSha256(download.fileName()), &reason));
        QVERIFY(!reason.isEmpty());
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
        qunsetenv("APPIMAGE");
    }

    // Changed between the download's check and the click on "Install Now".
    void rejectsFileChangedAfterTheCheck() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile old(dir.filePath("old.AppImage"));
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("original");
        old.close();
        QFile download(dir.filePath("download"));
        QVERIFY(download.open(QIODevice::WriteOnly));
        download.write(QByteArray::fromHex("7f454c4602010100414902") + "new version");
        download.close();
        const QString published = fileSha256(download.fileName());
        QVERIFY(download.open(QIODevice::Append));
        download.write("!");
        download.close();
        qputenv("APPIMAGE", old.fileName().toUtf8());
        QString reason;
        QVERIFY(!UpdateInstaller::install(download.fileName(), published, &reason));
        QVERIFY(!reason.isEmpty());
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
        qunsetenv("APPIMAGE");
    }

    void replacesAndRelaunches() {
        QTemporaryDir dir(QDir::tempPath() + "/traceview space ' quote.XXXXXX");
        QVERIFY(dir.isValid());
        const QString target = dir.filePath("TraceView ' $image.AppImage");
        const QString download = dir.filePath("download.AppImage");
        const QString marker = dir.filePath("restarted");
        QFile old(target);
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("original");
        old.close();
        // ELF padding can carry the type-2 AppImage signature. This executable
        // serves as the new image so the test exercises an actual exec/relaunch.
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), download));
        QFile image(download);
        QVERIFY(image.open(QIODevice::ReadWrite));
        QVERIFY(image.seek(8));
        QCOMPARE(image.write(QByteArray::fromHex("414902")), qint64(3));
        image.close();
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("APPIMAGE", target);
        environment.insert("TRACEVIEW_TEST_RESTART_MARKER", marker);
        const QString log = dir.filePath("update log's.txt");
        environment.insert("TRACEVIEW_UPDATE_LOG", log);
        QProcess child;
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"--apply", download});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitCode(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(marker), 10000);
        QVERIFY(QFileInfo(target).isExecutable());
        QVERIFY(old.open(QIODevice::ReadOnly));
        QVERIFY(image.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), image.readAll());
        QVERIFY(readAll(log).contains("replaced "));
        QVERIFY(readAll(log).contains("opening the new AppImage"));
    }
#endif
};

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().contains("--apply")) {
        QString reason;
        const QString file = app.arguments().last();
        if (!UpdateInstaller::install(file, fileSha256(file), &reason)) {
            qWarning() << reason;
            return 1;
        }
        return 0;
    }
    const QString reopened = qEnvironmentVariable("TRACEVIEW_TEST_REOPENED_MARKER");
    if (!reopened.isEmpty()) {
        QFile file(reopened);
        return file.open(QIODevice::WriteOnly) ? 0 : 3;
    }
    const QString marker = qEnvironmentVariable("TRACEVIEW_TEST_RESTART_MARKER");
    if (!marker.isEmpty()) {
#if defined(Q_OS_WIN)
        if (!app.arguments().contains("/UPDATE")) return 2;
#else
        if (!qEnvironmentVariableIsEmpty("APPIMAGE")) return 2;
#endif
        QFile file(marker);
        return file.open(QIODevice::WriteOnly) ? 0 : 3;
    }
    TestUpdateInstaller test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_updateinstaller.moc"
