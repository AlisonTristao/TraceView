// Accounts stored by earlier versions (one salted SHA-256), and what it takes
// to come back in Developer mode. Its own binary: the account manager reads
// the settings once per process, so each "launch" here is a process.

#include <QCryptographicHash>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "core/usermodemanager.h"

using traceview::UserModeManager;

namespace {

constexpr char kDirVariable[] = "TRACEVIEW_TEST_SETTINGS_DIR";
constexpr char kExpectVariable[] = "TRACEVIEW_TEST_EXPECT_DEVELOPER";

// "root" with the password "old-password", as earlier versions wrote it.
void writeLegacyAccount() {
    const QByteArray salt("0123456789abcdef");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(salt);
    hash.addData(QByteArray("old-password"));
    QSettings settings;
    settings.beginWriteArray("developerAccounts");
    settings.setArrayIndex(0);
    settings.setValue("username", "root");
    settings.setValue("passwordHash", hash.result());
    settings.setValue("salt", salt);
    settings.endArray();
}

}  // namespace

class TestUserModeLegacy : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void namingAUserDoesNotLogIn();
    void oldHashIsAcceptedOnceAndReplaced();
    void surroundingSpacesAreNotAnotherUser();
    void sessionComesBackOnTheNextLaunch();
    // Run by the case above, in a process of its own.
    void nextLaunch();

private:
    int launch(bool expectDeveloper) const;

    QTemporaryDir m_settingsDir;
};

void TestUserModeLegacy::initTestCase() {
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_usermodelegacy");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    const QString dir = qEnvironmentVariable(kDirVariable, m_settingsDir.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
    if (!qEnvironmentVariableIsSet(kDirVariable)) {
        QVERIFY(m_settingsDir.isValid());
        writeLegacyAccount();
        QSettings().setValue("session/developerUser", "root");
    }
}

void TestUserModeLegacy::namingAUserDoesNotLogIn() {
    UserModeManager& manager = UserModeManager::instance();
    QCOMPARE(manager.accountNames(), QStringList{"root"});
    QCOMPARE(manager.mode(), UserModeManager::UserMode::User);
}

void TestUserModeLegacy::oldHashIsAcceptedOnceAndReplaced() {
    UserModeManager& manager = UserModeManager::instance();
    const QByteArray before =
        QSettings().value("developerAccounts/1/passwordHash").toByteArray();
    QVERIFY(!manager.login("root", "wrong"));
    QCOMPARE(QSettings().value("developerAccounts/1/passwordHash").toByteArray(), before);

    QVERIFY(manager.login("root", "old-password"));
    QVERIFY(QSettings().value("developerAccounts/1/passwordHash").toByteArray() != before);
    QVERIFY(QSettings().value("developerAccounts/1/iterations").toInt() >= 10000);
    QVERIFY(!manager.login("root", "wrong"));
    QVERIFY(manager.login("root", "old-password"));
}

void TestUserModeLegacy::surroundingSpacesAreNotAnotherUser() {
    UserModeManager& manager = UserModeManager::instance();
    QVERIFY(!manager.addAccount(" root ", "another"));
    QCOMPARE(manager.accountNames(), QStringList{"root"});
}

int TestUserModeLegacy::launch(bool expectDeveloper) const {
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(kDirVariable, m_settingsDir.path());
    environment.insert(kExpectVariable, expectDeveloper ? "1" : "0");
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(QCoreApplication::applicationFilePath(), {"nextLaunch"});
    return process.waitForFinished(30000) ? process.exitCode() : -1;
}

void TestUserModeLegacy::sessionComesBackOnTheNextLaunch() {
    if (qEnvironmentVariableIsSet(kDirVariable)) {
        QSKIP("the launched process");
    }
    UserModeManager& manager = UserModeManager::instance();
    QVERIFY(manager.login("root", "old-password"));
    QCOMPARE(launch(true), 0);
    // The user's own new password keeps them logged in...
    QVERIFY(manager.changePassword("root", "new-password"));
    QCOMPARE(launch(true), 0);
    // ...and a token of another password does not.
    QSettings().setValue("session/developerToken", "0000");
    QCOMPARE(launch(false), 0);
    QVERIFY(manager.login("root", "new-password"));
    manager.logout();
    QCOMPARE(launch(false), 0);
}

void TestUserModeLegacy::nextLaunch() {
    if (!qEnvironmentVariableIsSet(kDirVariable)) {
        QSKIP("only in a process started by sessionComesBackOnTheNextLaunch()");
    }
    QCOMPARE(UserModeManager::instance().mode() == UserModeManager::UserMode::Developer,
             qEnvironmentVariable(kExpectVariable) == QLatin1String("1"));
}

QTEST_MAIN(TestUserModeLegacy)
#include "test_usermodelegacy.moc"
