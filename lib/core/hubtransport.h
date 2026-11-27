#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QtGlobal>

#include "core/transport.h"

namespace traceview {

class BtpBackend;
class DeviceConnection;

// A Transport with no port of its own: a robot behind the dongle's radio,
// multiplexed over the dongle's (parent) connection. Each robot is its own
// Device, with its own manifest, charts and terminal, on one cable.
//
// Inbound: the parent offers every frame's raw octets with their source_id
// (BtpBackend::hubFrameBytesReceived); this claims those from its robot.
// That is the whole demux rule, for every message type.
// Outbound: the child's BtpSession encodes under the ESP-NOW profile (the
// frame ends up in a radio datagram); the parent adds only the cable's
// framing and the dongle sends the same octets on the air.
//
// Nothing re-encodes, re-fragments or recomputes a CRC, so an end-to-end
// seal verifies at the robot; the parent holds no key for this traffic.
class HubTransport : public Transport {
    Q_OBJECT

public:
    // `peerSourceId` is the robot's BTP source_id, stable across reboots;
    // never the hub.peers channel index, which a dongle reboot reorders.
    // Zero means not configured: never connected, nothing claimed.
    explicit HubTransport(quint32 peerSourceId, QObject* parent = nullptr);

    // Binds this child to its parent (again to move, nullptr to detach). A
    // DeviceConnection, not a BtpBackend: the parent's phase is half of
    // isConnected().
    void attachTo(DeviceConnection* parent);

    quint32 peerSourceId() const {
        return m_peerSourceId;
    }

    // Whether attachTo() bound a parent that still exists. close() detaches,
    // so this is how DeviceConnection notices a child it has to re-attach.
    bool isAttached() const {
        return m_parent != nullptr;
    }

    // Repoints this child at a different robot. Separate from the constructor
    // because a Device can be reconfigured while it exists, exactly as a
    // serial device can be moved to another port; zero puts it back to "not
    // configured".
    void setPeerSourceId(quint32 peerSourceId);

    void close() override;

    // True when the parent's phase is Ready and a peer is configured. Ready,
    // not just an open port: before HELLO the dongle is in console mode and
    // its hub bindings are not re-issued, and a session that dies under an
    // open port must take the children down. Whether the robot answers is
    // hub.peers' business, not the transport's.
    bool isConnected() const override;

    // Hands one already-encoded frame to the parent to put on the wire.
    // Returns false without effect when there is no parent, the parent is not
    // connected, or the parent refuses the frame -- the same "went nowhere"
    // contract every other Transport::write() has.
    bool write(const QByteArray& frame) override;

private:
    void onParentFrameBytes(quint32 sourceId, const QByteArray& raw);
    // Re-evaluates isConnected() on any parent state or phase change.
    void onParentStateChanged();
    void detach();

    quint32 m_peerSourceId;
    // QPointer, not a raw pointer: a parent Device can be deleted while a
    // child still holds a reference to it, and a dangling parent here would
    // turn a UI action into a crash rather than a disconnect.
    QPointer<DeviceConnection> m_parent;
    QPointer<BtpBackend> m_parentBackend;
    // Mirrors the last state seen from the parent so close() can report
    // disconnected without waiting for the parent to change.
    bool m_open = false;
};

}  // namespace traceview
