#pragma once

#include <QByteArray>
#include <QString>

namespace traceview {

// Turns a typed password into the key that opens one BTP channel.
//
// Two independent keys, two passwords: an endpoint key E per robot (its data
// and commands, end to end) and a link key L per fleet (administers the radio
// link between a hub and its robots).
//
// One of three implementations of the same contract (the hub and this app
// derive from a typed password; the robot reads pre-derived keys). All must
// produce the same octets, and a mismatch only shows as a tag that will not
// verify. The canonical constants are in bally_OS/scripts/provision_key.py;
// tests/test_keyderivation.cpp checks against a vector that script produced.
// The salt is fixed so the three ends agree with no handshake.

// PBKDF2-HMAC-SHA256, 200000 iterations, salt "bally-kdf-salt-1", UTF-8
// password -> 16-octet AES-128-GCM key (BTP CIPHER_ID 0). Slow on purpose:
// call it once per connection, never in a send path. Empty password -> empty
// key.
QByteArray deriveChannelKey(const QString& password);

// The first 8 octets of HMAC-SHA256(key, label), where the label is
// "bally-canal-b" for an endpoint key and "bally-canal-c" for a link key.
//
// Lets a wrong password fail early and say which key is wrong. Public, safe
// to print (unlike the keys, which must never be logged).
QByteArray endpointKeyVerifyTag(const QByteArray& key);
QByteArray linkKeyVerifyTag(const QByteArray& key);

}  // namespace traceview
