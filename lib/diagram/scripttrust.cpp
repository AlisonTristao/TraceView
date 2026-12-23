#include "scripttrust.h"

#include <QCryptographicHash>
#include <QSet>
#include <QSettings>
#include <QStringList>

namespace traceview {

namespace {

const QString kAcceptedKey = QStringLiteral("scripts/accepted");

QSet<QString>& sessionAccepted() {
    static QSet<QString> s_accepted;
    return s_accepted;
}

QString fingerprint(const QString& source) {
    return QString::fromLatin1(
        QCryptographicHash::hash(source.toUtf8(), QCryptographicHash::Sha256).toHex());
}

}  // namespace

namespace ScriptTrust {

bool isAccepted(const QString& source) {
    if (source.trimmed().isEmpty()) {
        return true;
    }
    const QString id = fingerprint(source);
    return sessionAccepted().contains(id) ||
           QSettings().value(kAcceptedKey).toStringList().contains(id);
}

void accept(const QString& source) {
    if (source.trimmed().isEmpty()) {
        return;
    }
    const QString id = fingerprint(source);
    QSettings settings;
    QStringList accepted = settings.value(kAcceptedKey).toStringList();
    accepted.removeAll(id);
    accepted.append(id);
    while (accepted.size() > kMaxRemembered) {
        accepted.removeFirst();
    }
    settings.setValue(kAcceptedKey, accepted);
}

void acceptForSession(const QString& source) {
    sessionAccepted().insert(fingerprint(source));
}

}  // namespace ScriptTrust

}  // namespace traceview
