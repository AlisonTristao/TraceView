#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <btp/codec.hpp>
#include <btp/node.hpp>
#include <btp/stream.hpp>
#include <cstdint>
#include <memory>
#include <vector>

#include "protocol/btpbackend.h"

// The other end of a BtpBackend in the same process: a real BTP node with its
// own catalog, wired to the backend's bytes with no socket or port. For tests
// of what happens across sessions (reboot, reflash, another robot).
class BtpPeer : public QObject, public btp::NodeConfig {
public:
    struct Spec {
        quint32 source = 0x0A0B0C0D;
        quint32 boot = 1;
        int topics = 2;
        QByteArray prefix = "topic";  // topics are named prefix0, prefix1...
        QByteArray firmware = "1.0";
    };

    int manifestsToDrop = 0;  // answers lost on the way, counted down
    int manifestsSent = 0;
    int manifestRequests = 0;

    BtpPeer(traceview::BtpBackend& backend, const Spec& spec)
        : m_backend(backend),
          m_encoded(btp::kSerialMaxCobsBlockSize),
          m_decoded(btp::kSerialMaxFrameSize) {
        m_decoder = std::make_unique<btp::SerialDecoder>(m_encoded.data(), m_encoded.size(),
                                                         m_decoded.data(), m_decoded.size());
        connect(&backend, &traceview::Backend::bytesToWrite, this, &BtpPeer::receive);
        connect(&m_timer, &QTimer::timeout, this, [this] { m_node->routine(nowMs()); });
        m_timer.start(20);
        powerOn(spec);
    }

    // Starts over as `spec`: a reboot, a new firmware or another robot. The
    // caller drops and raises the link.
    void powerOn(const Spec& spec) {
        m_strings.clear();
        source_id = spec.source;
        boot_id = spec.boot;
        transport = btp::kSerialTransport;
        m_node = std::make_unique<Node>(*this, 4000);
        auto& catalog = m_node->catalog();
        catalog.add_source_info("fw_version", "Firmware", keep(spec.firmware));
        for (int i = 0; i < spec.topics; ++i) {
            auto topic = catalog.topic(quint16(i + 1), 1,
                                       keep(spec.prefix + QByteArray::number(i)));
            topic.f32("value");
            topic.end();
        }
        catalog.set_config_revision_auto();
        m_node->serve_catalog(std::uint8_t(btp::Role::Producer), m_uuid, "peer");
        m_hello = btp::HelloBuilder(btp::Role::Producer, m_uuid)
                      .config_revision(catalog.config_revision())
                      .build();
        m_node->enable_session(m_hello, 5000);
        m_node->begin(false);
        m_node->arm_session(nowMs());
        m_decoder->reset();
    }

    // A frame as it travels on a serial link: COBS between two delimiters.
    static QByteArray wireBytes(const std::uint8_t* frame, std::size_t size) {
        std::size_t capacity = 0;
        std::size_t written = 0;
        btp::cobs_max_encoded_size(size, &capacity);
        QByteArray out(int(capacity) + 2, '\0');
        btp::cobs_encode(frame, size, reinterpret_cast<std::uint8_t*>(out.data()) + 1, capacity,
                         &written);
        out.resize(int(written) + 2);
        out[int(written) + 1] = '\0';
        return out;
    }

    bool send(const std::uint8_t* frame, std::size_t size) override {
        constexpr quint16 kManifestData = 4;
        btp::DecodedFrame decoded{};
        if (btp::decode(frame, size, btp::kSerialTransport, &decoded) == btp::Error::Ok &&
            decoded.header.type == btp::MessageType::Control &&
            decoded.header.object_id == kManifestData && decoded.header.fragment_count > 1) {
            // A full catalog; NOT_MODIFIED and the rejections fit in one frame.
            if (decoded.header.fragment_index == 0) {
                ++manifestsSent;
                m_dropping = manifestsToDrop > 0;
                manifestsToDrop -= m_dropping ? 1 : 0;
            }
            if (m_dropping) {
                return true;
            }
        }
        const QByteArray out = wireBytes(frame, size);
        // Queued: a wire never answers from inside the write.
        QMetaObject::invokeMethod(
            &m_backend, [this, out] { m_backend.feedBytes(out); }, Qt::QueuedConnection);
        return true;
    }

private:
    using Node = btp::StaticNode<4, 600, 2048, 2048, 8, 48, 8192, 8, 4, 768, 12>;

    static std::uint64_t nowMs() {
        return std::uint64_t(QDateTime::currentMSecsSinceEpoch());
    }

    // The node's catalog holds pointers to its names.
    const char* keep(const QByteArray& text) {
        m_strings.append(text);
        return m_strings.last().constData();
    }

    void receive(const QByteArray& bytes) {
        constexpr quint16 kManifestRequest = 3;
        for (const char byte : bytes) {
            btp::DecodedFrame frame{};
            if (m_decoder->push(std::uint8_t(byte), &frame).event !=
                btp::SerialDecodeEvent::Frame) {
                continue;
            }
            if (frame.header.type == btp::MessageType::Control &&
                frame.header.object_id == kManifestRequest) {
                ++manifestRequests;
            }
            btp::ReceivedMessage message{};
            m_node->receive(frame, nowMs(), &message);
        }
    }

    traceview::BtpBackend& m_backend;
    std::uint8_t m_uuid[16] = {1, 2, 3};
    bool m_dropping = false;
    QList<QByteArray> m_strings;
    std::vector<std::uint8_t> m_encoded;
    std::vector<std::uint8_t> m_decoded;
    std::unique_ptr<btp::SerialDecoder> m_decoder;
    std::unique_ptr<Node> m_node;
    btp::Hello m_hello{};
    QTimer m_timer;
};
