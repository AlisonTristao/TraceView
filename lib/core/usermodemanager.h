#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace traceview {

// User mode (default) vs Developer mode, reached by logging in. The login
// is remembered across launches until logout, a password change or until the
// account is removed. MainWindow::applyUserMode() reacts to modeChanged().
//
// This locks the interface, not the data: the project files, the settings and
// the robot stay open to whoever uses the same computer account.
//
// Accounts are app-wide (QSettings), not per project; passwords are stored
// as salted PBKDF2. An account from before that keeps its salted SHA-256 until
// its next login. A default "admin" account is seeded when none exist.
class UserModeManager : public QObject {
    Q_OBJECT

public:
    enum class UserMode { User, Developer };

    static UserModeManager& instance();

    UserMode mode() const {
        return m_mode;
    }
    // Empty in User mode; the username passed to login() once in Developer
    // mode. Exposed so future auditing (log entries) can tag who made a
    // change -- no such logging exists yet, this just makes the identity
    // available.
    QString currentUserName() const {
        return m_currentUserName;
    }

    QStringList accountNames() const;

    bool login(const QString& username, const QString& password);
    void logout();

    // True only while the seeded default account ("admin", see the .cpp)
    // still has its build-shipped placeholder password -- i.e. the build
    // left TRACEVIEW_DEFAULT_ADMIN_PASSWORD unset AND nobody has changed
    // "admin"'s password since. Drives the warning MainWindow's Access menu
    // shows while logged in as developer; false for any build that set its
    // own password at configure time, regardless of account state.
    bool usingDefaultPassword() const;

    // Only meaningful while already in Developer mode -- every mutator below
    // is a no-op (returns false) otherwise.
    bool addAccount(const QString& username, const QString& password);
    // Refuses to remove the last remaining account -- dropping to zero would
    // just re-seed the default "admin" account on the next launch anyway
    // (see seedDefaultAccount()), so there's no point letting it happen.
    bool removeAccount(const QString& username);
    bool changePassword(const QString& username, const QString& newPassword);

signals:
    void modeChanged(UserMode mode);
    void accountsChanged();

private:
    UserModeManager();

    struct Account {
        QString username;
        QByteArray passwordHash;
        QByteArray salt;
        int iterations = 0;  // PBKDF2 rounds; 0 = one salted SHA-256
        // Whether the password is the build's default. Kept, as telling it
        // from the hash costs a whole PBKDF2.
        bool defaultPassword = false;
    };

    void loadAccounts();
    void saveAccounts() const;
    // Resumes the developer login saved by saveSession(), if its account
    // still exists. Constructor only, so no modeChanged() is emitted.
    void restoreSession();
    void saveSession() const;
    // Called once from the constructor when loadAccounts() leaves m_accounts
    // empty (a fresh install, or every account somehow got removed outside
    // the UI, e.g. a wiped QSettings) -- adds the fixed default "admin"
    // account so login always works without any first-run setup dialog.
    void seedDefaultAccount();
    int indexOfAccount(const QString& username) const;
    static QByteArray randomSalt();
    static QByteArray hashPassword(const QString& password, const QByteArray& salt,
                                   int iterations);
    static void setPassword(Account& account, const QString& password);
    // Proof stored beside the remembered username: needs the account's own
    // password hash, so the name alone does not log anyone in.
    static QByteArray sessionToken(const Account& account);

    UserMode m_mode = UserMode::User;
    QString m_currentUserName;
    QVector<Account> m_accounts;
};

}  // namespace traceview
