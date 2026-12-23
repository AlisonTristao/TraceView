#pragma once

#include <QDateTime>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <btp/codec.hpp>
#include <btp/node.hpp>
#include <btp/stream.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

using FakeRobotNode = btp::StaticNode<4, 600, 2048, 2048, 8, 48, 8192, 8, 4, 768, 12>;

// A robot on the local machine: a real BTP node behind a QTcpServer, for the
// connection tests that need an actual session (HELLO, a silent peer, a
// reboot) rather than a simulated transport. It serves a one-topic catalog.
class FakeRobot : public QObject, public btp::NodeConfig {
public:
    // Set to make the robot go mute: the TCP link stays open, nothing is
    // answered and nothing is sent.
    bool frozen = false;
    // TCP connections accepted, and HELLO frames received, since construction.
    int accepted = 0;
    int hellos = 0;

    explicit FakeRobot(quint32 sourceId = 0x0A0B0C0DU)
        : m_encoded(btp::kSerialMaxCobsBlockSize), m_decoded(btp::kSerialMaxFrameSize) {
        source_id = sourceId;
        boot_id = 1;
        transport = btp::kTcpTransport;
        m_decoder = std::make_unique<btp::SerialDecoder>(m_encoded.data(), m_encoded.size(),
                                                         m_decoded.data(), m_decoded.size());
        m_node = std::make_unique<FakeRobotNode>(*this, 4000);
        auto& catalog = m_node->catalog();
        catalog.add_source_info("name", "Name", "fake");
        auto topic = catalog.topic(1, 1, "topic");
        topic.f32("value");
        topic.end();
        catalog.set_config_revision_auto();
        m_node->serve_catalog(std::uint8_t(btp::Role::Producer), m_uuid, "fake");
        m_hello = btp::HelloBuilder(btp::Role::Producer, m_uuid)
                      .config_revision(catalog.config_revision())
                      .build();
        m_node->enable_session(m_hello, 5000);
        m_node->begin(false);

        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                ++accepted;
                dropClient();
                m_client = socket;
                m_decoder->reset();
                m_node->reset_link(0);
                m_node->arm_session(nowMs());
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    if (socket == m_client) {
                        receive(socket->readAll());
                    }
                });
                connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    if (socket == m_client) {
                        m_client = nullptr;
                        m_node->reset_link(0);
                        socket->deleteLater();
                    }
                });
            }
        });
        m_timer.setInterval(20);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (!frozen) {
                m_node->routine(nowMs());
            }
        });
        m_timer.start();
    }

    ~FakeRobot() override {
        // The node may still call send() from its timer while the members go.
        m_timer.stop();
        powerOff();
    }

    bool listen(quint16 port = 0, const QString& address = QStringLiteral("127.0.0.1")) {
        return m_server.listen(QHostAddress(address), port);
    }
    quint16 port() const {
        return m_server.serverPort();
    }
    bool hasClient() const {
        return m_client != nullptr;
    }
    // Drops the link the way a reboot does; the robot keeps listening.
    void dropClient() {
        if (m_client != nullptr) {
            QTcpSocket* client = m_client;
            m_client = nullptr;
            client->disconnect(this);
            client->abort();
            client->deleteLater();
        }
    }
    void powerOff() {
        m_server.close();
        dropClient();
    }

    bool send(const std::uint8_t* frame, std::size_t size) override {
        if (m_client == nullptr || frozen) {
            return false;
        }
        std::size_t capacity = 0;
        std::size_t written = 0;
        btp::cobs_max_encoded_size(size, &capacity);
        QByteArray out(int(capacity) + 2, '\0');  // one delimiter on each side
        btp::cobs_encode(frame, size, reinterpret_cast<std::uint8_t*>(out.data()) + 1, capacity,
                         &written);
        out.resize(int(written) + 2);
        out[int(written) + 1] = '\0';
        m_client->write(out);
        return true;
    }

private:
    static std::uint64_t nowMs() {
        return std::uint64_t(QDateTime::currentMSecsSinceEpoch());
    }

    void receive(const QByteArray& bytes) {
        if (frozen) {
            return;
        }
        for (const char byte : bytes) {
            btp::DecodedFrame frame{};
            const auto result = m_decoder->push(std::uint8_t(byte), &frame);
            if (result.event != btp::SerialDecodeEvent::Frame) {
                continue;
            }
            constexpr quint16 kHelloObjectId = 1;
            if (frame.header.type == btp::MessageType::Control &&
                frame.header.object_id == kHelloObjectId) {
                ++hellos;
            }
            btp::ReceivedMessage message{};
            m_node->receive(frame, nowMs(), &message);
        }
    }

    std::uint8_t m_uuid[16] = {1, 2, 3};
    std::vector<std::uint8_t> m_encoded;
    std::vector<std::uint8_t> m_decoded;
    std::unique_ptr<btp::SerialDecoder> m_decoder;
    std::unique_ptr<FakeRobotNode> m_node;
    btp::Hello m_hello{};
    QTcpServer m_server;
    QTcpSocket* m_client = nullptr;
    QTimer m_timer;
};
