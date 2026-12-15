#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <btp/codec.hpp>
#include <btp/fragmentation.hpp>
#include <btp/receiver.hpp>
#include <btp/stream.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "protocol/btpframe.h"

namespace traceview {

// The ceiling every received frame is decoded against, whatever the link:
// the widest any peer encodes with (a robot on TCP sends frames up to 8192
// octets). Only the send side follows the session's encode profile.
inline const btp::TransportLimits& btpReceiveLimits() {
    return btp::kTcpTransport;
}

// BTP v1 framing over raw byte chunks, independent of any transport:
// feedBytes() takes what arrived, bytesToWrite() is what to write back.
//
// Two independent axes, fixed at construction:
//   (a) Framing: how a frame is delimited on the link.
//   (b) btp::TransportLimits: the frame size ceiling sendFrame() applies.
//       Receiving always accepts up to btpReceiveLimits().
//
//   Serial      -> { CobsStream, Serial }
//   UsbHid      -> { PreFramed,  UsbHid }
//   HubChannel  -> { PreFramed,  EspNow }
//
// A HubChannel child talks to a robot behind an ESP-NOW radio, multiplexed
// over the parent dongle's serial link. It encodes 250-octet EspNow frames,
// so the dongle relays them to the air verbatim and never re-fragments.
// Relayed octets must cross intact: source_id/boot_id/sequence are the AEAD
// nonce (encryption.md section 4), so nothing on the relay path may re-encode
// or recompute the CRC. sendRawFrame() and frameBytesReceived() exist for that.
//
// - CobsStream (0x00 || COBS(frame) || 0x00, fragmentation-and-transports.md
//   3.2): feedBytes() takes arbitrary stream pieces. Decoded here rather than
//   by btp::SerialDecoder, which stops at the Serial ceiling (4096).
// - PreFramed: each feedBytes() call is exactly one frame candidate (a
//   de-padded HID report, an ESP-NOW datagram), decoded with btp::decode().
//   sendFrame() emits the raw frame unwrapped.
//
// Both share one reassembler: consumers never see isolated fragments. HELLO
// and sessions live above this class (BtpBackend, btp::Node).
class BtpSession : public QObject {
    Q_OBJECT

public:
    // Axis (a): how a frame is delimited on the physical link. See the class
    // comment for what each mode implies about feedBytes()/sendFrame().
    enum class Framing { CobsStream, PreFramed };

    struct Diagnostics {
        quint64 framesDecoded = 0;    // single-frame or reassembled-complete
        quint64 crcErrors = 0;        // CrcMismatch (either mode)
        quint64 frameErrors = 0;      // any other decode error (either mode)
        quint64 cobsErrors = 0;       // bad COBS block (CobsStream only)
        quint64 overflowDrops = 0;    // block past the receive ceiling (CobsStream only)
        quint64 reassemblyDrops = 0;  // Reassembler: InvalidFragment,
                                      // Conflict, MessageTooLarge, NoSlot
    };

    // See the class comment for the valid combinations.
    BtpSession(Framing framing, const btp::TransportLimits& encodeProfile,
              QObject* parent = nullptr);

    // Framing derived from the profile (framingFor()): Serial and UsbHid. A
    // HubChannel must use the two-axis constructor.
    explicit BtpSession(const btp::TransportLimits& transport = btp::kSerialTransport,
                        QObject* parent = nullptr);

    // CobsStream for the Serial profile (by max_frame_size), else PreFramed.
    // Only right for the one-axis constructor.
    static Framing framingFor(const btp::TransportLimits& transport);

    Framing framing() const {
        return m_framing;
    }
    const btp::TransportLimits& encodeProfile() const {
        return m_encodeProfile;
    }

    const Diagnostics& diagnostics() const {
        return m_diagnostics;
    }

    // Encodes under the encode profile, applies the framing and emits
    // bytesToWrite(). False, emitting nothing, on any encode failure. The
    // caller fragments oversized messages first (btp::make_fragment).
    bool sendFrame(const btp::Frame& frame);

    // Relay path: applies only the link framing to an already-encoded frame,
    // byte for byte, with no re-encode or CRC recompute (see the class
    // comment). False if the size cannot be a frame or COBS fails; content
    // is not validated. Used by the CobsStream parent holding the cable.
    bool sendRawFrame(const QByteArray& alreadyEncoded);

public slots:
    // CobsStream: any stream piece, in order. PreFramed: exactly one frame
    // candidate. Emits frameBytesReceived() per physical frame, then
    // frameReceived() per complete message, or frameRejected().
    void feedBytes(const QByteArray& data);

    // Drops the partial COBS candidate and every in-flight reassembly (on a
    // fresh connection).
    void reset();

signals:
    void frameReceived(const traceview::BtpFrame& frame);

    // One per frame sent, for the BTP traffic monitor only. A relayed frame
    // is decoded best-effort to fill it (empty header if that fails).
    void frameSent(const traceview::BtpFrame& frame);

    // One physical frame as the raw octets accepted (link framing stripped,
    // nothing else touched), for hub children (HubTransport), which decode
    // them in their own BtpSession: re-serializing would break the AEAD seal.
    // `sourceId` (always in the clear) is how the parent routes to a child.
    // Per fragment, before this session's own reassembly.
    void frameBytesReceived(quint32 sourceId, QByteArray raw);

    // For diagnostics only; no fallback parsing is attempted.
    void frameRejected(const QString& reason);
    void bytesToWrite(const QByteArray& data);

private:
    // One slot per fragmented message in flight. A message whose last
    // fragments never come holds its slot until the timeout, so few slots
    // would starve streams (audio blocks) for seconds.
    static constexpr std::size_t kReassemblySlotCount = 8;
    // Largest logical payload is the manifest, 49152 (commands.md section 6).
    static constexpr std::size_t kReassemblyStorageBytes = 65536;
    // Same as the dongle's reassembly timeout.
    static constexpr std::uint64_t kReassemblyTimeoutMs = 4000;

    void handleReassembly(const btp::DecodedFrame& fragment);

    // Fragment counts of in-flight messages, only for
    // TelemetrySample::fragmentCount (btp::Receiver resets it to 1).
    struct FragmentTally {
        quint32 sourceId = 0;
        quint32 bootId = 0;
        quint32 sequence = 0;
        quint8 count = 0;
        bool active = false;
    };
    // When every slot is busy the first is evicted (its count undercounts;
    // cosmetic only).
    void tallyFragment(const btp::Header& fragment);
    // Total fragments of the message just completed, releasing its slot; 1
    // for an unfragmented frame.
    quint8 consumeFragmentTally(const btp::Header& fragment);
    FragmentTally m_fragmentTally[kReassemblySlotCount];
    // Applies axis (a) to an encoded frame and emits bytesToWrite(). The one
    // write-side framing decision, shared by sendFrame() and sendRawFrame().
    bool emitFramed(const std::uint8_t* frame, std::size_t frameSize);

    Framing m_framing;
    btp::TransportLimits m_encodeProfile;

    // CobsStream receive state. Starts unsynchronized: bytes before the
    // first 0x00 are discarded, as is the rest of an oversized block.
    enum class StreamState { WaitingDelimiter, Collecting, DiscardingOverflow };
    // One COBS block (between delimiters) is complete: decode and deliver it.
    void decodeCobsBlock();
    StreamState m_streamState = StreamState::WaitingDelimiter;
    std::vector<std::uint8_t> m_encodedBuffer;  // sized for btpReceiveLimits()
    std::size_t m_encodedSize = 0;
    std::vector<std::uint8_t> m_decodedBuffer;

    static std::array<btp::ReassemblyStorage, kReassemblySlotCount> reassemblyViews(
        std::vector<std::uint8_t>& pool);
    // kReassemblySlotCount slices of kReassemblyStorageBytes, one per slot.
    std::vector<std::uint8_t> m_reassemblyPool;
    btp::ReassemblySlot m_reassemblySlots[kReassemblySlotCount];
    std::array<btp::ReassemblyStorage, kReassemblySlotCount> m_reassemblyStorage;
    // Reassembly and timeout sweep only (submit(DecodedFrame)); feedBytes()
    // does the decode.
    btp::Receiver m_receiver;
    // btp::Receiver copies a completed logical payload out and releases the
    // slot immediately; this is that copy's home, valid until the next submit.
    std::vector<std::uint8_t> m_reassembledOut;

    Diagnostics m_diagnostics;

    // Send scratch reused across frames. Copied out before emitting, so a
    // send re-entered from a bytesToWrite slot is safe.
    std::vector<std::uint8_t> m_sendFrameScratch;
    std::vector<std::uint8_t> m_sendCobsScratch;
};

}  // namespace traceview
