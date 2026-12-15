#include "protocol/btpsession.h"

#include <QDateTime>
#include <btp/codec.hpp>

namespace traceview {

namespace {
// Worst-case COBS block for a frame at the receive ceiling.
std::size_t receiveCobsBlockSize() {
    std::size_t size = 0;
    btp::cobs_max_encoded_size(btpReceiveLimits().max_frame_size, &size);
    return size;
}
}  // namespace

BtpSession::Framing BtpSession::framingFor(const btp::TransportLimits& transport) {
    // UsbHid (62) and EspNow (250) carry one bounded frame per chunk
    // (fragmentation-and-transports.md 3.1, 3.3).
    return transport.max_frame_size == btp::kSerialTransport.max_frame_size
               ? Framing::CobsStream
               : Framing::PreFramed;
}

std::array<btp::ReassemblyStorage, BtpSession::kReassemblySlotCount> BtpSession::reassemblyViews(
    std::vector<std::uint8_t>& pool) {
    std::array<btp::ReassemblyStorage, kReassemblySlotCount> views{};
    for (std::size_t i = 0; i < kReassemblySlotCount; ++i) {
        views[i] = {pool.data() + i * kReassemblyStorageBytes, kReassemblyStorageBytes};
    }
    return views;
}

BtpSession::BtpSession(Framing framing, const btp::TransportLimits& encodeProfile, QObject* parent)
    : QObject(parent),
      m_framing(framing),
      m_encodeProfile(encodeProfile),
      m_encodedBuffer(receiveCobsBlockSize()),
      m_decodedBuffer(btpReceiveLimits().max_frame_size),
      m_reassemblyPool(kReassemblySlotCount * kReassemblyStorageBytes),
      m_reassemblyStorage(reassemblyViews(m_reassemblyPool)),
      m_receiver(m_reassemblySlots, m_reassemblyStorage.data(), kReassemblySlotCount,
                 kReassemblyTimeoutMs, btpReceiveLimits()),
      m_reassembledOut(kReassemblyStorageBytes) {}

BtpSession::BtpSession(const btp::TransportLimits& transport, QObject* parent)
    : BtpSession(framingFor(transport), transport, parent) {}

bool BtpSession::emitFramed(const std::uint8_t* frame, std::size_t frameSize) {
    if (m_framing == Framing::PreFramed) {
        // The transport adds its own bounding (HID report header, none for
        // ESP-NOW).
        emit bytesToWrite(QByteArray(reinterpret_cast<const char*>(frame), int(frameSize)));
        return true;
    }

    // Sized from this frame, not the profile: always within what a peer's
    // SerialDecoder accepts.
    std::size_t cobsCapacity = 0;
    if (btp::cobs_max_encoded_size(frameSize, &cobsCapacity) != btp::CobsError::Ok) {
        return false;
    }
    if (m_sendCobsScratch.size() < cobsCapacity) {
        m_sendCobsScratch.resize(cobsCapacity);
    }
    std::uint8_t* cobsBlock = m_sendCobsScratch.data();
    std::size_t cobsBytes = 0;
    if (btp::cobs_encode(frame, frameSize, cobsBlock, cobsCapacity, &cobsBytes) !=
        btp::CobsError::Ok) {
        return false;
    }

    QByteArray packet;
    packet.reserve(int(cobsBytes) + 2);
    packet.append('\0');
    packet.append(reinterpret_cast<const char*>(cobsBlock), int(cobsBytes));
    packet.append('\0');
    emit bytesToWrite(packet);
    return true;
}

bool BtpSession::sendFrame(const btp::Frame& frame) {
    // Axis (b): the encode profile sets the buffer size; btp::encode()
    // enforces the ceiling.
    if (m_sendFrameScratch.size() < m_encodeProfile.max_frame_size) {
        m_sendFrameScratch.resize(m_encodeProfile.max_frame_size);
    }
    std::size_t frameBytes = 0;
    if (btp::encode(frame, m_encodeProfile, m_sendFrameScratch.data(),
                    m_encodeProfile.max_frame_size, &frameBytes) != btp::Error::Ok) {
        return false;
    }
    // Axis (a) is applied entirely separately, and knows nothing about which
    // profile produced these octets.
    if (!emitFramed(m_sendFrameScratch.data(), frameBytes)) {
        return false;
    }
    emit frameSent(BtpFrame::fromHeaderAndPayload(frame.header, frame.payload));
    return true;
}

bool BtpSession::sendRawFrame(const QByteArray& alreadyEncoded) {
    const std::size_t frameSize = static_cast<std::size_t>(alreadyEncoded.size());
    // Size checks only: these octets carry someone else's nonce and CRC.
    if (frameSize < btp::kV1MinimumFrameSize || frameSize > m_encodeProfile.max_frame_size) {
        return false;
    }
    if (!emitFramed(reinterpret_cast<const std::uint8_t*>(alreadyEncoded.constData()), frameSize)) {
        return false;
    }
    // Decoded only for frameSent() (the monitor). A failure does not undo
    // the send.
    btp::DecodedFrame decoded;
    if (btp::decode(reinterpret_cast<const std::uint8_t*>(alreadyEncoded.constData()), frameSize,
                    btpReceiveLimits(), &decoded) == btp::Error::Ok) {
        emit frameSent(BtpFrame::fromDecoded(decoded));
    } else {
        BtpFrame raw;
        raw.payload = alreadyEncoded;
        emit frameSent(raw);
    }
    return true;
}

void BtpSession::tallyFragment(const btp::Header& fragment) {
    for (FragmentTally& tally : m_fragmentTally) {
        if (tally.active && tally.sourceId == fragment.source_id &&
            tally.bootId == fragment.boot_id && tally.sequence == fragment.sequence) {
            if (tally.count < 255) {
                ++tally.count;
            }
            return;
        }
    }
    for (FragmentTally& tally : m_fragmentTally) {
        if (!tally.active) {
            tally = FragmentTally{fragment.source_id, fragment.boot_id, fragment.sequence, 1, true};
            return;
        }
    }
    // Both slots already track a different in-flight message: evict the
    // first rather than grow unbounded. See the header comment.
    m_fragmentTally[0] =
        FragmentTally{fragment.source_id, fragment.boot_id, fragment.sequence, 1, true};
}

quint8 BtpSession::consumeFragmentTally(const btp::Header& fragment) {
    for (FragmentTally& tally : m_fragmentTally) {
        if (tally.active && tally.sourceId == fragment.source_id &&
            tally.bootId == fragment.boot_id && tally.sequence == fragment.sequence) {
            const quint8 total = tally.count < 255 ? quint8(tally.count + 1) : tally.count;
            tally = FragmentTally{};
            return total;
        }
    }
    return 1;  // no prior fragment tracked -- this frame WAS the whole message
}

void BtpSession::handleReassembly(const btp::DecodedFrame& fragment) {
    const auto nowMs = static_cast<std::uint64_t>(QDateTime::currentMSecsSinceEpoch());
    btp::ReceivedMessage message;
    // Reassembly only (feedBytes() decoded). An unfragmented frame comes back
    // Complete without a slot; a completed message lands in m_reassembledOut.
    const btp::ReceiveOutcome outcome = m_receiver.submit(
        fragment, nowMs, m_reassembledOut.data(), m_reassembledOut.size(), &message);
    switch (outcome) {
        case btp::ReceiveOutcome::Complete: {
            ++m_diagnostics.framesDecoded;
            // Keyed on identity fields, which normalization keeps.
            BtpFrame frame = BtpFrame::fromHeaderAndPayload(message.header, message.payload);
            frame.fragmentCount = consumeFragmentTally(fragment.header);
            frame.fragmentIndex = 0;
            emit frameReceived(frame);
            break;
        }
        case btp::ReceiveOutcome::FragmentAccepted:
            tallyFragment(fragment.header);
            break;
        case btp::ReceiveOutcome::DuplicateFragment:
            // Waiting for more fragments (a duplicate is not tallied).
            break;
        case btp::ReceiveOutcome::DroppedReassembly:
            ++m_diagnostics.reassemblyDrops;
            emit frameRejected(QStringLiteral("reassembly rejected the fragment"));
            break;
        case btp::ReceiveOutcome::InvalidArgument:
            emit frameRejected(QStringLiteral("reassembler invalid argument"));
            break;
        case btp::ReceiveOutcome::DroppedCrc:
        case btp::ReceiveOutcome::DroppedDecode:
            // The submit(DecodedFrame) overload never returns these.
            break;
    }
}

void BtpSession::feedBytes(const QByteArray& data) {
    if (data.isEmpty()) {
        return;
    }

    // Expire stale reassemblies as bytes arrive, without a QTimer.
    m_receiver.expire(static_cast<std::uint64_t>(QDateTime::currentMSecsSinceEpoch()));

    if (m_framing == Framing::PreFramed) {
        // One bounded chunk. Not decoded against m_encodeProfile: a hub
        // child also receives the hub's own MANIFEST_DATA/SUBSCRIBE_RESULT,
        // which can exceed 250 octets.
        btp::DecodedFrame decoded;
        const btp::Error error =
            btp::decode(reinterpret_cast<const std::uint8_t*>(data.constData()),
                        static_cast<std::size_t>(data.size()), btpReceiveLimits(), &decoded);
        if (error == btp::Error::Ok) {
            // decode() accepted exactly 40 + payload_size octets: `data` is
            // the frame.
            emit frameBytesReceived(decoded.header.source_id, data);
            handleReassembly(decoded);
        } else {
            if (error == btp::Error::CrcMismatch) {
                ++m_diagnostics.crcErrors;
            } else {
                ++m_diagnostics.frameErrors;
            }
            emit frameRejected(QString::fromLatin1(btp::error_string(error)));
        }
        return;
    }

    for (unsigned char byte : data) {
        switch (m_streamState) {
            case StreamState::WaitingDelimiter:
                if (byte == 0) {
                    m_streamState = StreamState::Collecting;
                }
                break;
            case StreamState::DiscardingOverflow:
                if (byte == 0) {
                    m_encodedSize = 0;
                    m_streamState = StreamState::Collecting;
                }
                break;
            case StreamState::Collecting:
                if (byte == 0) {
                    decodeCobsBlock();
                } else if (m_encodedSize == m_encodedBuffer.size()) {
                    m_encodedSize = 0;
                    m_streamState = StreamState::DiscardingOverflow;
                    ++m_diagnostics.overflowDrops;
                    emit frameRejected(
                        QStringLiteral("serial candidate exceeded the COBS block limit"));
                } else {
                    m_encodedBuffer[m_encodedSize++] = byte;
                }
                break;
        }
    }
}

void BtpSession::decodeCobsBlock() {
    const std::size_t blockSize = m_encodedSize;
    m_encodedSize = 0;
    if (blockSize == 0) {
        return;  // back-to-back delimiters
    }
    std::size_t frameSize = 0;
    if (btp::cobs_decode(m_encodedBuffer.data(), blockSize, m_decodedBuffer.data(),
                         m_decodedBuffer.size(), &frameSize) != btp::CobsError::Ok) {
        ++m_diagnostics.cobsErrors;
        emit frameRejected(QStringLiteral("COBS decode error"));
        return;
    }
    btp::DecodedFrame decoded;
    const btp::Error error =
        btp::decode(m_decodedBuffer.data(), frameSize, btpReceiveLimits(), &decoded);
    if (error != btp::Error::Ok) {
        if (error == btp::Error::CrcMismatch) {
            ++m_diagnostics.crcErrors;
        } else {
            ++m_diagnostics.frameErrors;
        }
        emit frameRejected(QString::fromLatin1(btp::error_string(error)));
        return;
    }
    // Raw octets for hub children: located, never re-encoded (AEAD), and
    // copied because the next block overwrites the buffer.
    emit frameBytesReceived(decoded.header.source_id,
                            QByteArray(reinterpret_cast<const char*>(m_decodedBuffer.data()),
                                       int(frameSize)));
    handleReassembly(decoded);
}

void BtpSession::reset() {
    m_streamState = StreamState::WaitingDelimiter;
    m_encodedSize = 0;
    m_receiver.clear();
    for (FragmentTally& tally : m_fragmentTally) {
        tally = FragmentTally{};
    }
}

}  // namespace traceview
