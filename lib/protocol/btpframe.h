#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QtGlobal>
#include <btp/codec.hpp>

namespace traceview {

// Which way a captured frame was travelling, for the BTP traffic monitor
// (lib/diagnostics/framelog.h). Lives here rather than in traceview_diagnostics
// so BtpBackend can tag the frames it observes without the protocol layer
// depending on the UI layer.
enum class FrameDirection { Inbound, Outbound };

// Owning copy of a decoded BTP frame. btp::DecodedFrame points into a buffer
// the decoder reuses for the next frame, so BtpSession copies it into this
// (payload as a QByteArray) before emitting it across the event loop.
struct BtpFrame {
    btp::MessageType type = btp::MessageType::Invalid;
    quint16 flags = 0;
    quint32 sourceId = 0;
    quint32 bootId = 0;
    quint32 sequence = 0;
    quint64 timestampUs = 0;
    quint16 objectId = 0;
    quint8 fragmentIndex = 0;
    quint8 fragmentCount = 1;
    QByteArray payload;  // opaque; never converted to/from text before a
                         // channel-specific decoder interprets it.

    static BtpFrame fromDecoded(const btp::DecodedFrame& decoded);
    static BtpFrame fromHeaderAndPayload(const btp::Header& header, const btp::ByteView& payload);
};

}  // namespace traceview

Q_DECLARE_METATYPE(traceview::BtpFrame)
Q_DECLARE_METATYPE(traceview::FrameDirection)
