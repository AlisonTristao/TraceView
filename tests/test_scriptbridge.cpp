#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QtTest>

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

QTEST_MAIN(TestScriptBridge)
#include "test_scriptbridge.moc"
