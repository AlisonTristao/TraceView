#pragma once

#include <QByteArray>
#include <QObject>

namespace traceview {

// Watches the raw byte stream for the dongle's "BTP/1 CONSOLE\r\n" line,
// which it prints in the clear when it drops a session back to console
// (inactivity watchdog, SESSION_CLOSE, someone at the bench). HELLO itself is
// btp::Node::connect() in BtpBackend; this class only watches between
// onSessionEstablished() and onSessionLost().
//
// feedRawBytes() sees every byte off the wire, in parallel with
// BtpSession::feedBytes(). COBS bytes are harmless noise here.
class BtpHandshake : public QObject {
    Q_OBJECT

public:
    explicit BtpHandshake(QObject* parent = nullptr);

public slots:
    void feedRawBytes(const QByteArray& data);

    // HELLO_RESULT succeeded: start watching for the CONSOLE line.
    void onSessionEstablished();

    // Stop watching. Idempotent.
    void onSessionLost();

signals:
    // The session ended on the dongle's side (on its own or in answer to our
    // SESSION_CLOSE). The transport stays open, so nothing else notices.
    void consoleLineDetected();

private:
    bool m_established = false;
    QByteArray m_consoleWatchBuffer;  // bounded tail of recent raw bytes
};

}  // namespace traceview
