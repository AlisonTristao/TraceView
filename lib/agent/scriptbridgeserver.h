#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <functional>

class QTcpServer;
class QTcpSocket;

namespace traceview {

// What the script bridge needs from the app: the devices, their topics and a
// way to send commands. MainWindow's side is core/scriptbridgehost.h; tests
// use a fake. Device and topic are addressed by NAME (the device's name in
// the project, the topic's name in its manifest).
class ScriptBridgeBackend {
public:
    virtual ~ScriptBridgeBackend() = default;

    // [{"name","connected","topics":[{"name","fields":[...]}]}] for every
    // device of the project.
    virtual QJsonArray listDevices() const = 0;
    // Starts (or adds a reference to) the device subscription of `topic`;
    // `fields` gets its field names in manifest order. Empty on success, else
    // why not. Samples then arrive through ScriptBridgeServer::publishSample().
    // rateMillihz: the rate asked of the robot (0 = the bridge's default, 1 kHz). An on-event topic is resent
    // at the subscribed rate when nothing new happened, so a client should ask for the rate it needs.
    virtual QString subscribe(const QString& device, const QString& topic, QStringList* fields,
                              quint32 rateMillihz) = 0;
    // Drops one reference taken by subscribe().
    virtual void unsubscribe(const QString& device, const QString& topic) = 0;
    // Sends `text` to the device as a command. `done(ok, outputOrError)` runs
    // once: right away when waitMs <= 0 (ok = sent), else after waitMs with
    // what the device answered in that time.
    using CommandDone = std::function<void(bool ok, const QString& outputOrError)>;
    virtual void sendCommand(const QString& device, const QString& text, int waitMs,
                             CommandDone done) = 0;
};

// The local TCP port external programs (a C controller, MATLAB, Python)
// reach live telemetry and commands through: 127.0.0.1 only, JSON Lines (one
// object per line, "\n", UTF-8) both ways. Built for closed loops: every
// socket has TCP_NODELAY and every line is written the moment it exists --
// one stream line per telemetry sample, no batching.
// A browser can reach this port too: a connection whose first line is not a
// JSON object (an HTTP request, say) is closed with nothing executed. docs/SCRIPT_BRIDGE.md
// is the protocol.
class ScriptBridgeServer : public QObject {
    Q_OBJECT

public:
    static constexpr quint16 kDefaultPort = 5170;
    static constexpr int kProtocolVersion = 1;
    static constexpr int kMaxLineBytes = 64 * 1024;
    // A client this far behind (bytes queued in its socket) loses stream
    // lines until it catches up, then gets one {"dropped":N}.
    static constexpr qint64 kMaxQueuedBytes = 1024 * 1024;
    static constexpr int kMaxWaitMs = 10000;
    // Answers are never skipped, so a client that asks without reading is
    // disconnected once this much is waiting for it.
    static constexpr qint64 kMaxUnreadBytes = 8 * 1024 * 1024;
    static constexpr int kMaxClients = 32;

    explicit ScriptBridgeServer(ScriptBridgeBackend* backend, QObject* parent = nullptr);
    ~ScriptBridgeServer() override;

    // Listens on 127.0.0.1:`port` (0 = any free port, see port()). False with
    // `error` set when the port is taken. Idempotent while listening.
    bool start(quint16 port, QString* error = nullptr);
    // Drops every client (releasing their subscriptions).
    void stop();
    bool isListening() const;
    quint16 port() const;
    int clientCount() const {
        return int(m_clients.size());
    }

    // True when some client subscribed (device, topic) -- lets the host skip
    // building samples nobody reads.
    bool hasSubscribers(const QString& device, const QString& topic) const;
    // One complete sample of (device, topic), written at once to every
    // client subscribed to it. `timestampUs` is the device's clock.
    void publishSample(const QString& device, const QString& topic, quint64 timestampUs,
                       const QJsonObject& values);

signals:
    void clientConnected(const QString& peer);
    void clientDisconnected(const QString& peer);

private:
    struct Client {
        QByteArray input;
        QSet<QString> subscriptions;  // subscriptionKey()s
        qint64 dropped = 0;
        bool accepted = false;    // its first line was a JSON object
        bool discarding = false;  // skipping the rest of a line that was too long
    };

    static QString subscriptionKey(const QString& device, const QString& topic);
    void onNewConnection();
    void onReadyRead(QTcpSocket* socket);
    void onBytesWritten(QTcpSocket* socket);
    void onDisconnected(QTcpSocket* socket);
    // Ends a connection that is not (or cannot be) served: nothing more of
    // it is parsed, and `error`, when not empty, is its last line.
    void refuse(QTcpSocket* socket, const QString& error);
    void handleLine(QTcpSocket* socket, const QByteArray& line);
    void reply(QTcpSocket* socket, const QJsonValue& id, QJsonObject body);
    void replyError(QTcpSocket* socket, const QJsonValue& id, const QString& error);
    void writeLine(QTcpSocket* socket, const QJsonObject& object);
    void releaseSubscriptions(Client& client);

    ScriptBridgeBackend* m_backend;
    QTcpServer* m_server = nullptr;
    QHash<QTcpSocket*, Client> m_clients;
    // How many clients hold each subscriptionKey().
    QHash<QString, int> m_subscribers;
};

}  // namespace traceview
