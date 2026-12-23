#include "protocol/clocksync.h"

#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <btp/codec.hpp>
#include <utility>

#include "protocol/btpframe.h"
#include "protocol/btpsession.h"
#include "protocol/monotonicclock.h"
#include "protocol/protocolrouter.h"

namespace traceview {

namespace {

// BTP docs/commands.md sections 1-2: Command object_ids and the shell
// action ("run this line, capture its output"). Each side of the wire keeps
// its own copy of these fixed constants.
constexpr quint16 kCommandRequestObjectId = 0x0001;
constexpr quint16 kCommandResultObjectId = 0x0002;
constexpr quint16 kShellActionId = 0x0001;
constexpr quint16 kShellActionVersion = 0x0001;
constexpr std::size_t kRequestPrefixSize = 20;
constexpr std::size_t kResultPrefixSize = 22;  // up to and including message_size
constexpr quint8 kResultStatusSuccess = 0x00;

constexpr int kReplyTimeoutMs = 3000;
// Only correct a clock that is off by more than round-trip jitter explains.
constexpr qint64 kDriftToleranceSecs = 5;

void appendLe32(QByteArray& out, quint32 value) {
    out.append(static_cast<char>(value));
    out.append(static_cast<char>(value >> 8));
    out.append(static_cast<char>(value >> 16));
    out.append(static_cast<char>(value >> 24));
}

void appendLe16(QByteArray& out, quint16 value) {
    out.append(static_cast<char>(value));
    out.append(static_cast<char>(value >> 8));
}

quint32 readLe32(const QByteArray& data, int offset) {
    return quint32(quint8(data.at(offset))) | (quint32(quint8(data.at(offset + 1))) << 8) |
           (quint32(quint8(data.at(offset + 2))) << 16) |
           (quint32(quint8(data.at(offset + 3))) << 24);
}

quint16 readLe16(const QByteArray& data, int offset) {
    return quint16(quint8(data.at(offset))) | (quint16(quint8(data.at(offset + 1))) << 8);
}

}  // namespace

ClockSync::ClockSync(BtpSession* session, ProtocolRouter* router, QObject* parent,
                     EpochProvider epochProvider)
    : QObject(parent),
      m_session(session),
      m_epochProvider(epochProvider ? std::move(epochProvider)
                                    : EpochProvider([] { return QDateTime::currentSecsSinceEpoch(); })) {
    connect(router, &ProtocolRouter::commandFrameReceived, this,
            &ClockSync::onCommandFrameReceived);
    // Private request identity, see the header.
    m_clientSourceId = QRandomGenerator::global()->generate() | 1u;
    m_clientBootId = QRandomGenerator::global()->generate() | 1u;

    m_replyTimer.setSingleShot(true);
    connect(&m_replyTimer, &QTimer::timeout, this, &ClockSync::onReplyTimeout);
}

void ClockSync::onSessionEstablished(quint32 peerSourceId, quint32 peerBootId) {
    m_targetSourceId = peerSourceId;
    m_targetBootId = peerBootId;
    requestClock();
}

// The dash before the command is required: TinyShell's parse_command() finds
// the command name by '-', and without one answers FUNCTION_NOT_FOUND. The
// module name takes no dash.
void ClockSync::requestClock() {
    sendShellCommand(QStringLiteral("dongle -clock"), Pending::Clock);
}

void ClockSync::sendShellCommand(const QString& commandLine, Pending expecting) {
    if (m_targetSourceId == 0 || m_targetBootId == 0) {
        return;
    }

    const QByteArray commandBytes = commandLine.toUtf8();

    QByteArray payload;
    payload.reserve(int(kRequestPrefixSize) + commandBytes.size());
    appendLe32(payload, m_targetSourceId);
    appendLe32(payload, m_targetBootId);
    appendLe16(payload, kShellActionId);
    appendLe16(payload, kShellActionVersion);
    appendLe16(payload, 0);  // flags
    appendLe16(payload, 0);  // reserved
    appendLe32(payload, static_cast<quint32>(commandBytes.size()));
    payload.append(commandBytes);

    const quint32 sequence = m_nextSequence++;

    btp::Header header{};
    header.type = btp::MessageType::Command;
    header.flags = 0;
    header.source_id = m_clientSourceId;
    header.boot_id = m_clientBootId;
    header.sequence = sequence;
    header.timestamp_us = static_cast<quint64>(QDateTime::currentMSecsSinceEpoch()) * 1000ULL;
    header.object_id = kCommandRequestObjectId;
    header.fragment_index = 0;
    header.fragment_count = 1;

    btp::Frame frame{};
    frame.header = header;
    frame.payload.data = reinterpret_cast<const std::uint8_t*>(payload.constData());
    frame.payload.size = static_cast<std::size_t>(payload.size());

    if (!m_session->sendFrame(frame)) {
        return;
    }

    m_pendingSequence = sequence;
    m_pending = expecting;
    m_pendingSentAtMs = MonotonicClock::nowMs();
    m_replyTimer.start(kReplyTimeoutMs);
}

void ClockSync::onCommandFrameReceived(const BtpFrame& frame) {
    if (m_pending == Pending::None || frame.objectId != kCommandResultObjectId) {
        return;
    }
    if (static_cast<std::size_t>(frame.payload.size()) < kResultPrefixSize) {
        return;  // malformed COMMAND_RESULT; nothing usable
    }

    // Only the reply to our outstanding request counts, not a late one from
    // a timed-out attempt or another tool on this session.
    const quint32 requestSourceId = readLe32(frame.payload, 0);
    const quint32 requestBootId = readLe32(frame.payload, 4);
    const quint32 replyToSequence = readLe32(frame.payload, 8);
    if (requestSourceId != m_clientSourceId || requestBootId != m_clientBootId ||
        replyToSequence != m_pendingSequence) {
        return;
    }

    m_replyTimer.stop();
    const Pending completed = m_pending;
    m_pending = Pending::None;
    const qint64 rttMs = MonotonicClock::nowMs() - m_pendingSentAtMs;

    const quint8 status = quint8(frame.payload.at(16));
    const quint16 messageSize = readLe16(frame.payload, 20);
    if (static_cast<std::size_t>(frame.payload.size()) < kResultPrefixSize + messageSize) {
        return;  // truncated; nothing usable
    }
    const QString message =
        QString::fromUtf8(frame.payload.constData() + int(kResultPrefixSize), messageSize);

    if (status != kResultStatusSuccess) {
        emit statusMessage(
            tr("clock sync failed: %1 [RTT %2ms]").arg(message).arg(rttMs), 8000,
            StatusSeverity::Warning);
        return;
    }

    if (completed == Pending::Clock) {
        static const QRegularExpression kEpochPattern(QStringLiteral("epoch=(\\d+)"));
        const QRegularExpressionMatch match = kEpochPattern.match(message);
        if (!match.hasMatch()) {
            return;  // unexpected reply shape; nothing to correct against
        }

        const qint64 dongleEpoch = match.captured(1).toLongLong();
        const qint64 hostEpoch = m_epochProvider();
        const qint64 driftSecs = hostEpoch - dongleEpoch;
        if (qAbs(driftSecs) <= kDriftToleranceSecs) {
            return;  // close enough
        }

        // "@<unix seconds>", not a calendar string: the dongle parses a
        // calendar string with mktime() as local time, which shifts it under
        // a TZ.
        sendShellCommand(QStringLiteral("dongle -set_clock \"@%1\"").arg(hostEpoch),
                         Pending::SetClock);
    } else {
        emit statusMessage(
            tr("clock corrected (%1) [RTT %2ms]").arg(message).arg(rttMs), 5000,
            StatusSeverity::Success);
    }
}

void ClockSync::onReplyTimeout() {
    m_pending = Pending::None;
}

}  // namespace traceview
