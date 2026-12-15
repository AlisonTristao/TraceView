#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

namespace traceview {

// What every transport shares once open: bytes in, bytes out, connection
// state and errors. DeviceConnection wires it to the device's Backend.
// open() is not here: each transport's target differs (port and baud, HID
// path, host and port, BLE address, hub parent), so DeviceConnection calls
// the concrete one it built.
class Transport : public QObject {
    Q_OBJECT

public:
    explicit Transport(QObject* parent = nullptr) : QObject(parent) {}

    virtual void close() = 0;
    virtual bool isConnected() const = 0;
    // False, doing nothing, when not open: "went nowhere", not an error.
    virtual bool write(const QByteArray& data) = 0;

signals:
    void connectionStateChanged(bool connected);
    // Raw bytes as they arrive off the wire -- no frame decoding, no
    // protocol awareness. What that means concretely differs per transport
    // (a byte range off a COM port stream vs. one HID report's worth of
    // already-de-padded payload), but both hand fully assembled logical
    // chunks to the same Backend::feedBytes() slot either way.
    void dataReceived(const QByteArray& data);
    // Transport-level errors only (open failure, device unplugged
    // mid-session, etc.) -- never for malformed protocol data, which isn't
    // this layer's concern.
    void errorOccurred(const QString& message);
};

}  // namespace traceview
