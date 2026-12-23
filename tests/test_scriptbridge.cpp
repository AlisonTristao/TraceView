#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QtTest>
#include <memory>
#include <vector>

#include "agent/scriptbridgeserver.h"

using namespace traceview;

namespace {

// One device "furuta" with a topic "controle" (t, theta1).
class FakeBackend : public ScriptBridgeBackend {
public:
    QJsonArray listDevices() const override {
        return QJsonArray{QJsonObject{
            {"name", "furuta"},
            {"connected", true},
            {"topics", QJsonArray{QJsonObject{{"name", "controle"},
                                              {"fields", QJsonArray{"t", "theta1"}}}}}}};
    }
    QString subscribe(const QString& device, const QString& topic, QStringList* fields, quint32) override {
        if (device != QLatin1String("furuta") || topic != QLatin1String("controle")) {
            return QStringLiteral("no such topic");
        }
        ++refs;
        *fields = QStringList{"t", "theta1"};
        return {};
    }
    void unsubscribe(const QString&, const QString&) override {
        unsubscribedWhilePublishing |= publishing;
        --refs;
    }
    void sendCommand(const QString& device, const QString& text, int waitMs,
                     CommandDone done) override {
        commands.append(text);
        if (device != QLatin1String("furuta")) {
            done(false, QStringLiteral("device not connected"));
            return;
        }
        done(true, waitMs > 0 ? QStringLiteral("ok: ") + text : QString());
    }

    int refs = 0;
    bool publishing = false;  // set by a test around publishSample()
    bool unsubscribedWhilePublishing = false;
    QStringList commands;
};

class Client {
public:
    explicit Client(quint16 port) {
        socket.connectToHost(QHostAddress::LocalHost, port);
    }
    bool connected() {
        return socket.waitForConnected(2000);
    }
    void send(const QJsonObject& object) {
        socket.write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
        socket.flush();
    }
    // The next line, or an empty object after `timeoutMs`.
    QJsonObject next(int timeoutMs = 2000) {
        QElapsedTimer timer;
        timer.start();
        while (!socket.canReadLine()) {
            const int left = timeoutMs - int(timer.elapsed());
            if (left <= 0) {
                return {};
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            socket.waitForReadyRead(qMin(left, 10));
        }
        return QJsonDocument::fromJson(socket.readLine()).object();
    }

    QTcpSocket socket;
};

}  // namespace

class TestScriptBridge : public QObject {
    Q_OBJECT

private slots:
    void helloPingListAndErrors();
    void subscribeStreamsEachSample();
    void commandsWithAndWithoutId();
    void disconnectReleasesSubscriptions();
    void httpRequestNeverRunsItsBody();
    void badFirstLineIsAnsweredOnceAndClosed();
    void restOfTooLongLineIsNotParsed();
    void resetClientIsDroppedAfterThePublish();
    void clientThatNeverReadsIsDisconnected();
    void clientCountIsLimited();
};

void TestScriptBridge::helloPingListAndErrors() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client client(server.port());
    QVERIFY(client.connected());
    QJsonObject hello = client.next();
    QCOMPARE(hello.value("hello").toString(), QStringLiteral("traceview"));
    QCOMPARE(hello.value("protocol").toInt(), 1);

    client.send({{"id", 1}, {"op", "ping"}});
    QJsonObject pong = client.next();
    QCOMPARE(pong.value("id").toInt(), 1);
    QVERIFY(pong.value("ok").toBool());

    client.send({{"id", 2}, {"op", "list"}});
    const QJsonObject list = client.next();
    QVERIFY(list.value("ok").toBool());
    QCOMPARE(list.value("devices").toArray().first().toObject().value("name").toString(),
             QStringLiteral("furuta"));

    client.send({{"id", 3}, {"op", "nope"}});
    const QJsonObject unknown = client.next();
    QCOMPARE(unknown.value("id").toInt(), 3);
    QVERIFY(!unknown.value("ok").toBool());
    QVERIFY(!unknown.value("error").toString().isEmpty());

    client.socket.write("not json\n");
    const QJsonObject invalid = client.next();
    QVERIFY(!invalid.contains("id"));
    QVERIFY(!invalid.value("ok").toBool());
}

void TestScriptBridge::subscribeStreamsEachSample() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client client(server.port());
    QVERIFY(client.connected());
    client.next();  // hello

    client.send({{"id", 1}, {"op", "subscribe"}, {"device", "furuta"}, {"topic", "nada"}});
    QVERIFY(!client.next().value("ok").toBool());
    QVERIFY(!server.hasSubscribers("furuta", "controle"));

    client.send({{"id", 2}, {"op", "subscribe"}, {"device", "furuta"}, {"topic", "controle"}});
    const QJsonObject subscribed = client.next();
    QVERIFY(subscribed.value("ok").toBool());
    QCOMPARE(subscribed.value("fields").toArray().size(), 2);
    QVERIFY(server.hasSubscribers("furuta", "controle"));
    QCOMPARE(backend.refs, 1);

    // A second subscribe of the same topic takes no second reference.
    client.send({{"id", 3}, {"op", "subscribe"}, {"device", "furuta"}, {"topic", "controle"}});
    QVERIFY(client.next().value("ok").toBool());
    QCOMPARE(backend.refs, 1);

    // Each sample is its own line, right away.
    const double theta = 0.123456789012;
    server.publishSample("furuta", "controle", 1234567,
                         QJsonObject{{"t", 0.02}, {"theta1", theta}});
    server.publishSample("furuta", "controle", 1254567, QJsonObject{{"t", 0.04}, {"theta1", 0.5}});
    server.publishSample("furuta", "outro", 1, QJsonObject{{"x", 1}});  // nobody wants it
    const QJsonObject first = client.next();
    QCOMPARE(first.value("device").toString(), QStringLiteral("furuta"));
    QCOMPARE(first.value("topic").toString(), QStringLiteral("controle"));
    QCOMPARE(first.value("ts").toInteger(), qint64(1234567));
    QCOMPARE(first.value("v").toObject().value("theta1").toDouble(), theta);
    const QJsonObject second = client.next();
    QCOMPARE(second.value("v").toObject().value("t").toDouble(), 0.04);
    QVERIFY(client.next(200).isEmpty());

    client.send({{"id", 4}, {"op", "unsubscribe"}});
    QVERIFY(client.next().value("ok").toBool());
    QCOMPARE(backend.refs, 0);
    QVERIFY(!server.hasSubscribers("furuta", "controle"));
}

void TestScriptBridge::commandsWithAndWithoutId() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client client(server.port());
    QVERIFY(client.connected());
    client.next();  // hello

    // Fire and forget: sent, no answer.
    client.send({{"op", "command"}, {"device", "furuta"}, {"text", "furuta -a 1, 2"}});
    QVERIFY(client.next(200).isEmpty());
    QCOMPARE(backend.commands, QStringList{"furuta -a 1, 2"});

    client.send({{"id", 7}, {"op", "command"}, {"device", "furuta"}, {"text", "furuta -status"}});
    const QJsonObject quick = client.next();
    QCOMPARE(quick.value("id").toInt(), 7);
    QVERIFY(quick.value("ok").toBool());
    QVERIFY(!quick.contains("output"));

    client.send({{"id", 8},
                 {"op", "command"},
                 {"device", "furuta"},
                 {"text", "furuta -status"},
                 {"wait_ms", 50}});
    const QJsonObject waited = client.next();
    QCOMPARE(waited.value("output").toString(), QStringLiteral("ok: furuta -status"));

    // An error comes back even without an id.
    client.send({{"op", "command"}, {"device", "outro"}, {"text", "x"}});
    const QJsonObject error = client.next();
    QVERIFY(!error.value("ok").toBool());
    QVERIFY(!error.contains("id"));
}

void TestScriptBridge::disconnectReleasesSubscriptions() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    {
        Client client(server.port());
        QVERIFY(client.connected());
        client.next();  // hello
        client.send({{"id", 1}, {"op", "subscribe"}, {"device", "furuta"}, {"topic", "controle"}});
        QVERIFY(client.next().value("ok").toBool());
        QCOMPARE(server.clientCount(), 1);
        client.socket.disconnectFromHost();
    }
    QTRY_COMPARE(server.clientCount(), 0);
    QCOMPARE(backend.refs, 0);
}

void TestScriptBridge::httpRequestNeverRunsItsBody() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    const QByteArray body = "\n{\"op\":\"command\",\"device\":\"furuta\",\"text\":\"go\"}\n";
    const QByteArray head = "POST / HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: http://example.com\r\n"
                            "Content-Type: text/plain\r\nContent-Length: " +
                            QByteArray::number(body.size()) + "\r\n\r\n";
    // In one segment, and with the body arriving after the head was handled.
    for (const bool split : {false, true}) {
        Client client(server.port());
        QVERIFY(client.connected());
        QVERIFY(client.next().contains("hello"));
        client.socket.write(split ? head : head + body);
        client.socket.flush();
        if (split) {
            QTest::qWait(50);
            client.socket.write(body);
            client.socket.flush();
        }
        QTRY_COMPARE(client.socket.state(), QAbstractSocket::UnconnectedState);
        QVERIFY(client.socket.readAll().isEmpty());
        QTRY_COMPARE(server.clientCount(), 0);
        QVERIFY(backend.commands.isEmpty());
    }
}

void TestScriptBridge::badFirstLineIsAnsweredOnceAndClosed() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client client(server.port());
    QVERIFY(client.connected());
    client.next();  // hello
    client.socket.write(
        "hi\nstill here\n{\"op\":\"command\",\"device\":\"furuta\",\"text\":\"go\"}\n");
    client.socket.flush();
    const QJsonObject error = client.next();
    QVERIFY(error.contains("error"));
    QTRY_COMPARE(client.socket.state(), QAbstractSocket::UnconnectedState);
    QVERIFY(client.socket.readAll().isEmpty());
    QVERIFY(backend.commands.isEmpty());
}

void TestScriptBridge::restOfTooLongLineIsNotParsed() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client client(server.port());
    QVERIFY(client.connected());
    client.next();  // hello
    client.send({{"id", 1}, {"op", "ping"}});
    QVERIFY(client.next().value("ok").toBool());

    client.socket.write(QByteArray(ScriptBridgeServer::kMaxLineBytes + 1, ' '));
    client.socket.flush();
    QVERIFY(client.next().contains("error"));
    client.send({{"op", "command"}, {"device", "furuta"}, {"text", "tail"}});
    client.send({{"id", 2}, {"op", "ping"}});
    QCOMPARE(client.next().value("id").toInt(), 2);
    QVERIFY(backend.commands.isEmpty());
}

void TestScriptBridge::resetClientIsDroppedAfterThePublish() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client gone(server.port());
    Client stays(server.port());
    for (Client* client : {&gone, &stays}) {
        QVERIFY(client->connected());
        client->next();  // hello
        client->send({{"id", 1}, {"op", "subscribe"}, {"device", "furuta"}, {"topic", "controle"}});
        QVERIFY(client->next().value("ok").toBool());
    }
    QCOMPARE(backend.refs, 2);

    // No event loop from here on: the server learns of the reset by writing.
    gone.socket.abort();
    constexpr int kSamples = 20;
    backend.publishing = true;
    for (int i = 0; i < kSamples; ++i) {
        server.publishSample("furuta", "controle", quint64(i), QJsonObject{{"t", i}});
        QTest::qSleep(5);
    }
    backend.publishing = false;
    QVERIFY(!backend.unsubscribedWhilePublishing);
    QTRY_COMPARE(backend.refs, 1);
    QCOMPARE(server.clientCount(), 1);
    for (int i = 0; i < kSamples; ++i) {
        QCOMPARE(stays.next().value("ts").toInt(-1), i);
    }
}

void TestScriptBridge::clientThatNeverReadsIsDisconnected() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    Client client(server.port());
    QVERIFY(client.connected());
    client.next();  // hello
    client.socket.setReadBufferSize(1);
    // An answer of about 60 KB each: the id comes back.
    const QByteArray ask =
        "{\"op\":\"ping\",\"id\":\"" + QByteArray(60 * 1024, 'x') + "\"}\n";
    for (int i = 0; i < 400 && client.socket.state() == QAbstractSocket::ConnectedState; ++i) {
        client.socket.write(ask);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QTRY_COMPARE(server.clientCount(), 0);
}

void TestScriptBridge::clientCountIsLimited() {
    FakeBackend backend;
    ScriptBridgeServer server(&backend);
    QVERIFY(server.start(0));
    std::vector<std::unique_ptr<Client>> clients;
    for (int i = 0; i < ScriptBridgeServer::kMaxClients; ++i) {
        clients.push_back(std::make_unique<Client>(server.port()));
        QVERIFY(clients.back()->connected());
        QVERIFY(clients.back()->next().contains("hello"));
    }
    Client extra(server.port());
    QVERIFY(extra.connected());
    QVERIFY(extra.next().contains("error"));
    QTRY_COMPARE(extra.socket.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(server.clientCount(), ScriptBridgeServer::kMaxClients);

    clients.pop_back();
    QTRY_COMPARE(server.clientCount(), ScriptBridgeServer::kMaxClients - 1);
    Client next(server.port());
    QVERIFY(next.connected());
    QVERIFY(next.next().contains("hello"));
}

QTEST_MAIN(TestScriptBridge)
#include "test_scriptbridge.moc"
