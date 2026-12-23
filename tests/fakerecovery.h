#pragma once

// A TraceKit recovery on a local QTcpServer, shared by the OTA tests.

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryFile>

#include <algorithm>

// A TraceKit recovery in miniature: GET /status with a fixed nonce, POST
// /update and /reboot recorded as they arrive. Enough HTTP/1.1 for
// QNetworkAccessManager (Content-Length bodies, keep-alive).
class FakeRecovery : public QObject {
public:
    struct Request {
        QByteArray method, path, body;
        QHash<QByteArray, QByteArray> headers;  // lowercase names
    };

    QByteArray nonce = QByteArray::fromHex("a0a1a2a3a4a5a6a7a8a9aaabacadaeaf");
    QString auth = QStringLiteral("hmac-sha256");
    qint64 maxSize = 1 << 20;
    bool deflate = false;  // announce "encodings": ["deflate"], as a current recovery does
    bool inRecovery = true;      // false: the application is running, nothing answers as a recovery
    bool refuseSignature = false;  // 401 to every signed request
    bool stallUpdate = false;      // takes the image and never answers
    QVector<Request> requests;

    FakeRecovery() {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { serve(socket); });
            }
        });
        m_server.listen(QHostAddress::LocalHost);
    }
    int count(const QByteArray& path) const {
        return static_cast<int>(std::count_if(requests.begin(), requests.end(),
                                              [&](const Request& r) { return r.path == path; }));
    }
    QString address() const { return QStringLiteral("127.0.0.1:%1").arg(m_server.serverPort()); }

private:
    void serve(QTcpSocket* socket) {
        QByteArray& buffer = m_buffers[socket];
        buffer += socket->readAll();
        for (;;) {
            const int end = buffer.indexOf("\r\n\r\n");
            if (end < 0) return;
            Request request;
            const QList<QByteArray> lines = buffer.left(end).split('\n');
            const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
            request.method = first.value(0);
            request.path = first.value(1);
            for (int i = 1; i < lines.size(); ++i) {
                const int colon = lines[i].indexOf(':');
                if (colon > 0) {
                    request.headers.insert(lines[i].left(colon).trimmed().toLower(),
                                           lines[i].mid(colon + 1).trimmed());
                }
            }
            const int length = request.headers.value("content-length", "0").toInt();
            if (buffer.size() < end + 4 + length) return;  // body still arriving
            request.body = buffer.mid(end + 4, length);
            buffer.remove(0, end + 4 + length);
            requests.append(request);
            reply(socket, request);
        }
    }

    void reply(QTcpSocket* socket, const Request& request) {
        QByteArray body;
        QByteArray status = "200 OK";
        if (!inRecovery) {
            status = "404 Not Found";
        } else if (request.path != "/status" && refuseSignature) {
            status = "401 Unauthorized";
            body = "bad signature";
        } else if (request.path == "/update" && stallUpdate) {
            return;
        } else if (request.path == "/status") {
            body = QJsonDocument(QJsonObject{
                                     {"mode", "recovery"},
                                     {"name", "bancada"},
                                     {"chip", "esp32s3"},
                                     {"recovery", "0.1.0"},
                                     {"reason", "command"},
                                     {"ota_ready", true},
                                     {"auth", auth},
                                     {"nonce", QString::fromLatin1(nonce.toHex())},
                                     {"max_size", static_cast<double>(maxSize)},
                                     {"app", QJsonObject{{"valid", true},
                                                         {"project", "sensor"},
                                                         {"version", "1.2.0"}}},
                                     {"encodings", deflate ? QJsonArray{"deflate"} : QJsonArray{}},
                                 })
                       .toJson(QJsonDocument::Compact);
        } else if (request.path == "/update") {
            body = "OK. Rebooting into sensor 1.3.0.";
        } else if (request.path == "/reboot") {
            body = "OK. Rebooting into the application.";
        } else {
            status = "404 Not Found";
        }
        socket->write("HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size()) +
                      "\r\nContent-Type: text/plain\r\n\r\n" + body);
    }

    QTcpServer m_server;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};

inline QByteArray testKey() {
    QByteArray key;
    for (int i = 0; i < 16; ++i) key.append(static_cast<char>(i));
    return key;
}

// Writes `content` to a temporary file and returns its path.
inline QString writeImage(QTemporaryFile& file, const QByteArray& content) {
    file.open();
    file.write(content);
    file.close();
    return file.fileName();
}
