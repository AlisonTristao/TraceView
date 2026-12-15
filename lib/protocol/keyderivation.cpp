#include "protocol/keyderivation.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QPasswordDigestor>

namespace traceview {

namespace {

// The derivation contract, and the only place these values appear in this
// project. Their canonical definition is bally_OS/scripts/provision_key.py;
// changing one here without changing it there and in the hub's own console
// command silently stops this application from talking to any robot already
// provisioned.
const char kKdfSalt[] = "bally-kdf-salt-1";  // 16 octets, no NUL
constexpr int kKdfIterations = 200000;
constexpr int kKeyLength = 16;  // AES-128-GCM, BTP CIPHER_ID 0
constexpr int kVerifyTagLength = 8;

const char kEndpointLabel[] = "bally-canal-b";
const char kLinkLabel[] = "bally-canal-c";

QByteArray verifyTag(const QByteArray& key, const char* label) {
    if (key.isEmpty()) {
        return QByteArray();
    }
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256, key);
    mac.addData(QByteArray::fromRawData(label, int(qstrlen(label))));
    return mac.result().left(kVerifyTagLength);
}

}  // namespace

QByteArray deriveChannelKey(const QString& password) {
    if (password.isEmpty()) {
        return QByteArray();
    }
    // Qt's PBKDF2, not a hand-written loop: an almost-right KDF gives an
    // entirely wrong key. QPasswordDigestor is why this library links QtNetwork.
    return QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(),
        QByteArray::fromRawData(kKdfSalt, int(sizeof(kKdfSalt) - 1)), kKdfIterations, kKeyLength);
}

QByteArray endpointKeyVerifyTag(const QByteArray& key) {
    return verifyTag(key, kEndpointLabel);
}

QByteArray linkKeyVerifyTag(const QByteArray& key) {
    return verifyTag(key, kLinkLabel);
}

}  // namespace traceview
