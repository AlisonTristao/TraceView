#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVector>
#include <QtGlobal>
#include <functional>

#include "backend/controlcommand.h"
#include "backend/statusseverity.h"
#include "telemetry/catalogtopicinfo.h"
#include "telemetry/deviceinforecord.h"
#include "telemetry/statustopicrecord.h"
#include "telemetry/subscriptionstate.h"
#include "telemetry/telemetrybinding.h"

namespace traceview {

// The protocol layer above a Transport: gives the raw bytes meaning
// (telemetry samples, topic subscriptions, terminal and commands). Depends
// only on traceview_telemetry, never on BTP, so another protocol could plug
// in here. BtpBackend (protocol/btpbackend.h) is the implementation.
class Backend : public QObject {
    Q_OBJECT

public:
    explicit Backend(QObject* parent = nullptr) : QObject(parent) {}

    // Registers one consumer of (sourceId, topicId) wanting at least
    // `requestedRateMillihz`, returning an opaque handle to pass back to
    // removeSubscriber()/updateSubscriber(). Returns 0 (no consumer
    // registered) when any argument is zero.
    virtual quint64 addSubscriber(quint32 sourceId, quint16 topicId,
                                  quint32 requestedRateMillihz) = 0;
    // Moves an existing consumer to another topic and/or rate, returning the
    // handle to keep using. Passing 0 as `handle` is the same as
    // addSubscriber().
    virtual quint64 updateSubscriber(quint64 handle, quint32 sourceId, quint16 topicId,
                                     quint32 requestedRateMillihz) = 0;
    // Drops one consumer. A handle of 0 or an unknown handle is ignored.
    virtual void removeSubscriber(quint64 handle) = 0;
    // Current per-topic view, for display. Only topics with at least one
    // live consumer (or an in-flight request for one) appear.
    virtual QVector<TopicSubscriptionState> subscriptions() const = 0;
    // Last per-topic metrics this backend has received, keyed by (sourceId,
    // topicId). Empty when the backend has none to report.
    virtual QVector<StatusTopicRecord> topicStatuses() const = 0;
    // Every (source, topic) schema the device announced, for display.
    // Empty until the first manifest exchange completes.
    virtual QVector<CatalogTopicInfo> catalogTopics() const = 0;

public slots:
    // Raw bytes arriving off the transport (SerialManager::dataReceived).
    virtual void feedBytes(const QByteArray& data) = 0;
    // Transport up: negotiate a session. Down: forget its grants.
    virtual void onTransportConnectionChanged(bool connected) = 0;
    // The transport rejected an outbound write. The default is deliberately
    // empty so non-BTP backends can opt in without changing their contract.
    virtual void onTransportWriteRejected(const QString& reason) {
        Q_UNUSED(reason);
    }
    // Raw bytes typed into a serial monitor/terminal widget, to be framed
    // and sent as this backend sees fit.
    virtual void sendTerminalIn(const QByteArray& bytes) = 0;
    // A control widget's command line. BtpBackend sends a COMMAND_REQUEST to
    // a robot (hub child or direct session) and does nothing otherwise.
    virtual void sendCommand(const QByteArray& text) = 0;

public:
    // A command from the dashboard control `controlId`, delivered as its
    // `kind` asks (controlcommand.h). False when it was refused: it neither
    // went out nor waits to. The default sends it like any other command.
    virtual bool sendControlCommand(const QString& controlId, const QByteArray& text,
                                    ControlCommandKind kind) {
        Q_UNUSED(controlId);
        if (kind != ControlCommandKind::ValueSettled) {
            sendCommand(text);
        }
        return true;
    }
    // A command whose output code needs (TraceKit's "cfg -json 0"): `done`
    // runs once with the output or the failure; nothing reaches the status
    // bar. The default answers "not supported". Not a slot (callback).
    using CommandResultFn = std::function<void(bool ok, const QString& output)>;
    virtual void runCommand(const QString& commandLine, CommandResultFn done) {
        Q_UNUSED(commandLine);
        done(false, QStringLiteral("this connection does not run commands"));
    }

public slots:
    // The dongle's hub.peers view of this hub child's robot (fed by
    // MainWindow): whether it was heard recently and its boot. A child has
    // no HELLO, so this is how it notices a reboot or a return.
    virtual void onPeerPresence(bool online, quint32 bootId) {
        Q_UNUSED(online);
        Q_UNUSED(bootId);
    }

signals:
    // Bytes this backend needs written to the transport (connect to
    // SerialManager::write()).
    void bytesToWrite(const QByteArray& data);
    // A one-off status line for the status bar and notifications.
    // `timeoutMs` is how long it stays; `severity` see statusseverity.h.
    void statusMessage(const QString& text, int timeoutMs,
                       traceview::StatusSeverity severity = traceview::StatusSeverity::Info);
    // One decoded telemetry value for `binding`, with its origin timestamp.
    void fieldSample(const traceview::TelemetryFieldBinding& binding, quint64 timestampUs,
                     double value);
    // One array field, whole (TelemetryFieldRouter::arraySample()): the only
    // way an array longer than TelemetryFieldRouter::kMaxFannedArrayElements
    // arrives, e.g. a block of an audio stream.
    void arraySample(const traceview::TelemetryFieldBinding& binding, quint64 timestampUs,
                     const QVector<float>& values);
    // Every fieldSample()/arraySample() of one sample of (sourceId, topicId)
    // has been emitted (TelemetryFieldRouter::sampleDecoded()).
    void sampleComplete(quint32 sourceId, quint16 topicId, quint64 timestampUs);
    // One complete UTF8 telemetry document. Unlike fieldSample(), textual
    // telemetry is identified by its topic as a whole (it has no field id).
    void textSample(quint32 sourceId, quint16 topicId, quint64 timestampUs,
                    const QString& text);
    // One OPAQUE_BYTES document, undecoded, for a consumer that knows the
    // layout. Consumers must use `schemaVersion`, never infer it from length.
    void binarySample(quint32 sourceId, quint16 topicId, quint64 timestampUs,
                      quint8 fragmentCount, const QByteArray& body, quint16 schemaVersion = 1);
    // Bytes received back for a terminal/serial-monitor widget (the reply
    // side of sendTerminalIn()).
    void terminalDataReceived(const QByteArray& data);
    // One firmware log line. `severity` is a raw octet (LogSeverity for BTP).
    void logReceived(quint64 timestampUs, quint32 sourceId, quint32 bootId, quint32 sequence,
                     quint8 severity, const QString& message);
    // Any change to a topic's state (grant, rejection, rate change,
    // subscriber count) -- a UI refresh hook, coarse on purpose.
    void subscriptionsChanged();
    // Per-topic metrics were updated (topicStatuses() has fresh data).
    void statusReceived();
    // catalogTopics() changed: UI caches built from it should re-fetch.
    void catalogChanged();
    // The device identified itself. Shown live under "Reported by device",
    // never persisted.
    void deviceIdentified(const QString& btpVersion, const QString& btpId);
    // True when the session's sealed messages stop opening with the
    // configured key (wrong or missing password), false once one opens
    // again or the link restarts.
    void keyRejected(bool rejected);
    // The device's source_info (BTP commands.md 3.12: firmware, chip, name).
    // Empty on disconnect, never persisted.
    void deviceInfoReported(const QVector<traceview::DeviceInfoRecord>& info);
    // The transport is open but the session is dead and will not recover:
    // the owner should close the connection and let its retry reopen it
    // (DeviceConnection's retry only runs for a transport that is down).
    void sessionRecoveryNeeded();
};

}  // namespace traceview
