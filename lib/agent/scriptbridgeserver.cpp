#include "agent/scriptbridgeserver.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

namespace traceview {

namespace {

// How long a refused connection gets to read its last line.
constexpr int kRefusedLingerMs = 2000;

// "POST / HTTP/1.1": a browser or an HTTP library, which could not read a
// JSON Lines answer anyway.
bool looksLikeHttp(const QByteArray& line) {
    return line.contains(" HTTP/");
}

}  // namespace

ScriptBridgeServer::ScriptBridgeServer(ScriptBridgeBackend* backend, QObject* parent)
    : QObject(parent), m_backend(backend) {}

ScriptBridgeServer::~ScriptBridgeServer() {
    stop();
}

bool ScriptBridgeServer::start(quint16 port, QString* error) {
    if (isListening()) {
        return true;
    }
    if (!m_server) {
        m_server = new QTcpServer(this);
        connect(m_server, &QTcpServer::newConnection, this, &ScriptBridgeServer::onNewConnection);
    }
    if (!m_server->listen(QHostAddress::LocalHost, port)) {
        if (error) {
            *error = m_server->errorString();
        }
        return false;
    }
    return true;
}

void ScriptBridgeServer::stop() {
    const QList<QTcpSocket*> sockets = m_clients.keys();
    for (QTcpSocket* socket : sockets) {
        releaseSubscriptions(m_clients[socket]);
        m_clients.remove(socket);
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    if (m_server) {
        m_server->close();
    }
}

bool ScriptBridgeServer::isListening() const {
    return m_server && m_server->isListening();
}

quint16 ScriptBridgeServer::port() const {
    return m_server ? m_server->serverPort() : 0;
}

QString ScriptBridgeServer::subscriptionKey(const QString& device, const QString& topic) {
    return device + QLatin1Char('\n') + topic;
}

bool ScriptBridgeServer::hasSubscribers(const QString& device, const QString& topic) const {
    return m_subscribers.value(subscriptionKey(device, topic)) > 0;
}

void ScriptBridgeServer::publishSample(const QString& device, const QString& topic,
                                       quint64 timestampUs, const QJsonObject& values) {
    const QString key = subscriptionKey(device, topic);
    if (m_subscribers.value(key) <= 0) {
        return;
    }
    QByteArray line;
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (!it->subscriptions.contains(key)) {
            continue;
        }
        QTcpSocket* socket = it.key();
        if (socket->state() != QAbstractSocket::ConnectedState) {
            continue;  // onDisconnected() is on its way
        }
        if (socket->bytesToWrite() > kMaxQueuedBytes) {
            ++it->dropped;  // reported by onBytesWritten() once it drains
            continue;
        }
        if (line.isEmpty()) {
            const QJsonObject object{{"device", device},
                                     {"topic", topic},
                                     {"ts", qint64(timestampUs)},
                                     {"v", values}};
            line = QJsonDocument(object).toJson(QJsonDocument::Compact);
            line.append('\n');
        }
        socket->write(line);
        socket->flush();
    }
}

void ScriptBridgeServer::onNewConnection() {
    while (QTcpSocket* socket = m_server->nextPendingConnection()) {
        if (m_clients.size() >= kMaxClients) {
            refuse(socket, QStringLiteral("too many clients"));
            continue;
        }
        // Nagle off: a 50 Hz loop can't wait for the next segment to fill.
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        m_clients.insert(socket, Client{});
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        connect(socket, &QTcpSocket::bytesWritten, this,
                [this, socket](qint64) { onBytesWritten(socket); });
        // Queued: a write to a connection the peer reset disconnects it on the
        // spot, and dropping the client there would change m_clients (and the
        // backend's subscriptions) while publishSample() walks them.
        connect(
            socket, &QTcpSocket::disconnected, this, [this, socket] { onDisconnected(socket); },
            Qt::QueuedConnection);
        writeLine(socket, QJsonObject{{"hello", "traceview"}, {"protocol", kProtocolVersion}});
        emit clientConnected(QStringLiteral("%1:%2")
                                 .arg(socket->peerAddress().toString())
                                 .arg(socket->peerPort()));
    }
}

void ScriptBridgeServer::onReadyRead(QTcpSocket* socket) {
    auto it = m_clients.find(socket);
    if (it == m_clients.end()) {
        return;
    }
    it->input.append(socket->readAll());
    for (;;) {
        it = m_clients.find(socket);  // a handler may have dropped the client
        if (it == m_clients.end()) {
            return;
        }
        const qsizetype newline = it->input.indexOf('\n');
        if (newline < 0) {
            if (it->discarding) {
                it->input.clear();
            } else if (it->input.size() > kMaxLineBytes) {
                if (!it->accepted) {
                    refuse(socket, QStringLiteral("line longer than 64 KB"));
                    return;
                }
                it->input.clear();
                it->discarding = true;
                replyError(socket, QJsonValue(), QStringLiteral("line longer than 64 KB"));
            }
            return;
        }
        const QByteArray line = it->input.left(newline).trimmed();
        it->input.remove(0, newline + 1);
        if (it->discarding) {
            it->discarding = false;
            continue;
        }
        if (!line.isEmpty()) {
            handleLine(socket, line);
        }
    }
}

void ScriptBridgeServer::onBytesWritten(QTcpSocket* socket) {
    auto it = m_clients.find(socket);
    if (it == m_clients.end() || it->dropped == 0 || socket->bytesToWrite() > kMaxQueuedBytes / 2) {
        return;
    }
    const qint64 dropped = it->dropped;
    it->dropped = 0;
    writeLine(socket, QJsonObject{{"dropped", dropped}});
}

void ScriptBridgeServer::onDisconnected(QTcpSocket* socket) {
    auto it = m_clients.find(socket);
    if (it == m_clients.end()) {
        return;
    }
    releaseSubscriptions(*it);
    m_clients.erase(it);
    const QString peer =
        QStringLiteral("%1:%2").arg(socket->peerAddress().toString()).arg(socket->peerPort());
    socket->deleteLater();
    emit clientDisconnected(peer);
}

void ScriptBridgeServer::releaseSubscriptions(Client& client) {
    for (const QString& key : std::as_const(client.subscriptions)) {
        const int left = m_subscribers.value(key) - 1;
        if (left > 0) {
            m_subscribers.insert(key, left);
        } else {
            m_subscribers.remove(key);
        }
        const qsizetype split = key.indexOf(QLatin1Char('\n'));
        m_backend->unsubscribe(key.left(split), key.mid(split + 1));
    }
    client.subscriptions.clear();
}

void ScriptBridgeServer::refuse(QTcpSocket* socket, const QString& error) {
    auto it = m_clients.find(socket);
    if (it != m_clients.end()) {
        releaseSubscriptions(*it);
        m_clients.erase(it);
        emit clientDisconnected(QStringLiteral("%1:%2")
                                    .arg(socket->peerAddress().toString())
                                    .arg(socket->peerPort()));
    }
    socket->disconnect(this);
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    // Thrown away rather than left unread: closing with unread input resets
    // the connection, and the peer could lose the last line.
    connect(socket, &QTcpSocket::readyRead, socket, [socket] { socket->readAll(); });
    QTimer::singleShot(kRefusedLingerMs, socket, [socket] {
        socket->abort();
        socket->deleteLater();
    });
    if (!error.isEmpty()) {
        replyError(socket, QJsonValue(), error);
    }
    socket->disconnectFromHost();
}

void ScriptBridgeServer::handleLine(QTcpSocket* socket, const QByteArray& line) {
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        const auto it = m_clients.constFind(socket);
        if (it != m_clients.constEnd() && !it->accepted) {
            // Not one of our clients. Reading on would run whatever it says
            // next: the body of a web page's POST can hold a valid command.
            refuse(socket, looksLikeHttp(line)
                               ? QString()
                               : QStringLiteral("the first line must be a JSON object"));
            return;
        }
        replyError(socket, QJsonValue(), QStringLiteral("invalid JSON object"));
        return;
    }
    if (auto it = m_clients.find(socket); it != m_clients.end()) {
        it->accepted = true;
    }
    const QJsonObject request = document.object();
    const QJsonValue id = request.value("id");
    const QString op = request.value("op").toString();

    if (op == QLatin1String("ping")) {
        reply(socket, id, {});
    } else if (op == QLatin1String("list")) {
        reply(socket, id, {{"devices", m_backend->listDevices()}});
    } else if (op == QLatin1String("subscribe")) {
        const QString device = request.value("device").toString();
        const QString topic = request.value("topic").toString();
        if (device.isEmpty() || topic.isEmpty()) {
            replyError(socket, id, QStringLiteral("subscribe needs \"device\" and \"topic\""));
            return;
        }
        // "rate" [Hz], optional: 0 or absent = the bridge's default
        const double rateHz = qBound(0.0, request.value("rate").toDouble(0.0), 1000.0);
        QStringList fields;
        const QString error =
            m_backend->subscribe(device, topic, &fields, static_cast<quint32>(rateHz * 1000.0 + 0.5));
        if (!error.isEmpty()) {
            replyError(socket, id, error);
            return;
        }
        auto it = m_clients.find(socket);
        if (it == m_clients.end()) {
            m_backend->unsubscribe(device, topic);
            return;
        }
        const QString key = subscriptionKey(device, topic);
        if (it->subscriptions.contains(key)) {
            m_backend->unsubscribe(device, topic);  // this client already holds one
        } else {
            it->subscriptions.insert(key);
            m_subscribers[key] += 1;
        }
        reply(socket, id, {{"fields", QJsonArray::fromStringList(fields)}});
    } else if (op == QLatin1String("unsubscribe")) {
        auto it = m_clients.find(socket);
        if (it != m_clients.end()) {
            releaseSubscriptions(*it);
        }
        reply(socket, id, {});
    } else if (op == QLatin1String("command")) {
        const QString device = request.value("device").toString();
        const QString text = request.value("text").toString();
        if (device.isEmpty() || text.isEmpty()) {
            replyError(socket, id, QStringLiteral("command needs \"device\" and \"text\""));
            return;
        }
        const int waitMs = qBound(0, request.value("wait_ms").toInt(0), kMaxWaitMs);
        const bool answer = !id.isUndefined() && !id.isNull();
        QPointer<QTcpSocket> guard(socket);
        m_backend->sendCommand(device, text, waitMs,
                               [this, guard, id, answer, waitMs](bool ok, const QString& out) {
                                   if (!guard || !m_clients.contains(guard)) {
                                       return;
                                   }
                                   if (!ok) {
                                       // An error is worth a line even
                                       // without an id: the loop is blind.
                                       replyError(guard, id, out);
                                   } else if (answer) {
                                       reply(guard, id,
                                             waitMs > 0 ? QJsonObject{{"output", out}}
                                                        : QJsonObject{});
                                   }
                               });
    } else {
        replyError(socket, id,
                   op.isEmpty() ? QStringLiteral("missing \"op\"")
                                : QStringLiteral("unknown op \"%1\"").arg(op));
    }
}

void ScriptBridgeServer::reply(QTcpSocket* socket, const QJsonValue& id, QJsonObject body) {
    if (!id.isUndefined() && !id.isNull()) {
        body.insert("id", id);
    }
    body.insert("ok", true);
    writeLine(socket, body);
}

void ScriptBridgeServer::replyError(QTcpSocket* socket, const QJsonValue& id,
                                    const QString& error) {
    QJsonObject body{{"ok", false}, {"error", error}};
    if (!id.isUndefined() && !id.isNull()) {
        body.insert("id", id);
    }
    writeLine(socket, body);
}

void ScriptBridgeServer::writeLine(QTcpSocket* socket, const QJsonObject& object) {
    if (socket->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    if (socket->bytesToWrite() > kMaxUnreadBytes) {
        socket->abort();
        return;
    }
    QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    line.append('\n');
    socket->write(line);
    socket->flush();
}

}  // namespace traceview
