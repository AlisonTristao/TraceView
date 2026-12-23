#include "core/usermodemanager.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QSettings>

#include "usermodedefaults.h"

namespace traceview {

namespace {
constexpr char kAccountsGroup[] = "developerAccounts";
// Username of the developer session to resume on the next launch; absent
// while in User mode.
constexpr char kSessionUserKey[] = "session/developerUser";
constexpr char kSessionTokenKey[] = "session/developerToken";
// A login runs this on the UI thread, phones included: about a quarter of a
// second on a desktop.
constexpr int kPasswordIterations = 50000;
constexpr int kPasswordHashLength = 32;
// Multiple of sizeof(quint32) -- randomSalt() fills it via
// QRandomGenerator::fillRange(), which works in quint32 units.
constexpr int kSaltLength = 16;
}  // namespace

UserModeManager& UserModeManager::instance() {
    static UserModeManager manager;
    return manager;
}

UserModeManager::UserModeManager() {
    loadAccounts();
    if (m_accounts.isEmpty()) {
        seedDefaultAccount();
    }
    restoreSession();
}

void UserModeManager::restoreSession() {
    QSettings settings;
    const int index = indexOfAccount(settings.value(kSessionUserKey).toString());
    if (index < 0 ||
        settings.value(kSessionTokenKey).toByteArray() != sessionToken(m_accounts[index])) {
        // Never logged in, logged out, or the account or its password is gone
        // since.
        settings.remove(kSessionUserKey);
        settings.remove(kSessionTokenKey);
        return;
    }
    m_currentUserName = m_accounts[index].username;
    m_mode = UserMode::Developer;
}

void UserModeManager::saveSession() const {
    QSettings settings;
    const int index = m_mode == UserMode::Developer ? indexOfAccount(m_currentUserName) : -1;
    if (index >= 0) {
        settings.setValue(kSessionUserKey, m_currentUserName);
        settings.setValue(kSessionTokenKey, sessionToken(m_accounts[index]));
    } else {
        settings.remove(kSessionUserKey);
        settings.remove(kSessionTokenKey);
    }
}

QStringList UserModeManager::accountNames() const {
    QStringList names;
    names.reserve(m_accounts.size());
    for (const Account& account : m_accounts) {
        names.append(account.username);
    }
    return names;
}

int UserModeManager::indexOfAccount(const QString& username) const {
    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts[i].username.compare(username, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

QByteArray UserModeManager::randomSalt() {
    QByteArray salt;
    salt.resize(kSaltLength);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(salt.data()),
                                          kSaltLength / int(sizeof(quint32)));
    return salt;
}

QByteArray UserModeManager::hashPassword(const QString& password, const QByteArray& salt,
                                         int iterations) {
    if (iterations > 0) {
        return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, password.toUtf8(),
                                                  salt, iterations, kPasswordHashLength);
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(salt);
    hash.addData(password.toUtf8());
    return hash.result();
}

void UserModeManager::setPassword(Account& account, const QString& password) {
    account.salt = randomSalt();
    account.iterations = kPasswordIterations;
    account.passwordHash = hashPassword(password, account.salt, account.iterations);
    account.defaultPassword = password == QString::fromLatin1(kDefaultAdminPassword);
}

QByteArray UserModeManager::sessionToken(const Account& account) {
    return QMessageAuthenticationCode::hash(account.username.toUtf8(), account.passwordHash,
                                            QCryptographicHash::Sha256)
        .toHex();
}

bool UserModeManager::usingDefaultPassword() const {
    // Only worth checking at all if the build left the password at its
    // shipped placeholder in the first place -- a deployment that set its
    // own TRACEVIEW_DEFAULT_ADMIN_PASSWORD never matches kDefaultAdminPassword
    // below (see usermodedefaults.h.in), so this is also just a cheap
    // early-out.
    if (!kDefaultAdminPasswordIsPlaceholder) {
        return false;
    }
    const int index = indexOfAccount(QString::fromLatin1(kDefaultAdminUsername));
    return index >= 0 && m_accounts[index].defaultPassword;
}

void UserModeManager::seedDefaultAccount() {
    Account account;
    account.username = QString::fromLatin1(kDefaultAdminUsername);
    setPassword(account, QString::fromLatin1(kDefaultAdminPassword));
    m_accounts.append(account);
    saveAccounts();
}

bool UserModeManager::login(const QString& username, const QString& password) {
    const int index = indexOfAccount(username);
    if (index < 0) {
        return false;
    }
    Account& account = m_accounts[index];
    if (hashPassword(password, account.salt, account.iterations) != account.passwordHash) {
        return false;
    }
    if (account.iterations != kPasswordIterations) {
        // Only here is the password itself at hand.
        setPassword(account, password);
        saveAccounts();
    }
    m_currentUserName = account.username;
    m_mode = UserMode::Developer;
    saveSession();
    emit modeChanged(m_mode);
    return true;
}

void UserModeManager::logout() {
    if (m_mode == UserMode::User) {
        return;
    }
    m_mode = UserMode::User;
    m_currentUserName.clear();
    saveSession();
    emit modeChanged(m_mode);
}

bool UserModeManager::addAccount(const QString& username, const QString& password) {
    const QString name = username.trimmed();
    if (m_mode != UserMode::Developer || name.isEmpty() || password.isEmpty()) {
        return false;
    }
    if (indexOfAccount(name) >= 0) {
        return false;
    }
    Account account;
    account.username = name;
    setPassword(account, password);
    m_accounts.append(account);
    saveAccounts();
    emit accountsChanged();
    return true;
}

bool UserModeManager::removeAccount(const QString& username) {
    if (m_mode != UserMode::Developer || m_accounts.size() <= 1) {
        return false;
    }
    const int index = indexOfAccount(username);
    if (index < 0) {
        return false;
    }
    m_accounts.removeAt(index);
    saveAccounts();
    emit accountsChanged();
    return true;
}

bool UserModeManager::changePassword(const QString& username, const QString& newPassword) {
    if (m_mode != UserMode::Developer || newPassword.isEmpty()) {
        return false;
    }
    const int index = indexOfAccount(username);
    if (index < 0) {
        return false;
    }
    setPassword(m_accounts[index], newPassword);
    saveAccounts();
    saveSession();  // the current user may be the one whose token just changed
    emit accountsChanged();
    return true;
}

void UserModeManager::loadAccounts() {
    QSettings settings;
    const int count = settings.beginReadArray(kAccountsGroup);
    m_accounts.clear();
    m_accounts.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        Account account;
        account.username = settings.value("username").toString();
        account.passwordHash = settings.value("passwordHash").toByteArray();
        account.salt = settings.value("salt").toByteArray();
        account.iterations = settings.value("iterations", 0).toInt();
        account.defaultPassword =
            account.iterations > 0
                ? settings.value("defaultPassword").toBool()
                : hashPassword(QString::fromLatin1(kDefaultAdminPassword), account.salt, 0) ==
                      account.passwordHash;
        if (!account.username.isEmpty()) {
            m_accounts.append(account);
        }
    }
    settings.endArray();
}

void UserModeManager::saveAccounts() const {
    QSettings settings;
    settings.beginWriteArray(kAccountsGroup);
    for (int i = 0; i < m_accounts.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("username", m_accounts[i].username);
        settings.setValue("passwordHash", m_accounts[i].passwordHash);
        settings.setValue("salt", m_accounts[i].salt);
        settings.setValue("iterations", m_accounts[i].iterations);
        settings.setValue("defaultPassword", m_accounts[i].defaultPassword);
    }
    settings.endArray();
}

}  // namespace traceview
