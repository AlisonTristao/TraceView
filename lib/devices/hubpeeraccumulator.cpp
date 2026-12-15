#include "devices/hubpeeraccumulator.h"

namespace traceview {

namespace {

// Index into HubPeerAccumulator::m_columns. Order matches fieldNames().
enum Column { kChannel = 0, kSourceId, kBootId, kMac, kLastSeenMs, kOnline, kRssi, kRttMs, kColumnCount };

// `mac` arrives as one flat uint8 array of six octets per peer, not as a
// per-peer array -- PACKED_LE has no nested arrays (telemetry.md 4.1).
constexpr int kMacOctets = 6;

QString formatMac(const QVector<double>& macColumn, int peerIndex) {
    const int base = peerIndex * kMacOctets;
    if (base + kMacOctets > macColumn.size()) {
        return QString();
    }
    QString mac;
    mac.reserve(kMacOctets * 3 - 1);
    for (int i = 0; i < kMacOctets; ++i) {
        if (i > 0) {
            mac += QLatin1Char(':');
        }
        mac += QStringLiteral("%1")
                   .arg(quint8(macColumn.at(base + i)), 2, 16, QLatin1Char('0'))
                   .toUpper();
    }
    return mac;
}

}  // namespace

QVector<QString> HubPeerAccumulator::fieldNames() {
    return {QStringLiteral("channel"), QStringLiteral("source_id"),    QStringLiteral("boot_id"),
            QStringLiteral("mac"),     QStringLiteral("last_seen_ms"), QStringLiteral("online"),
            QStringLiteral("rssi"),    QStringLiteral("rtt_ms")};
}

bool HubPeerAccumulator::resolve(const QHash<quint16, QString>& fieldIdToName) {
    const QVector<QString> names = fieldNames();

    QHash<quint16, int> mapping;
    for (auto it = fieldIdToName.constBegin(); it != fieldIdToName.constEnd(); ++it) {
        const int column = int(names.indexOf(it.value()));
        if (column >= 0) {
            mapping.insert(it.key(), column);
        }
    }
    // Size alone is not enough -- two ids naming the same field would reach
    // it while leaving another column unbound. Check every column is covered.
    QVector<bool> covered(names.size(), false);
    for (int column : mapping) {
        covered[column] = true;
    }
    if (covered.contains(false)) {
        m_columnByFieldId.clear();
        m_columns.clear();
        return false;
    }

    m_columnByFieldId = mapping;
    m_columns = QVector<QVector<double>>(names.size());
    return true;
}

void HubPeerAccumulator::append(quint16 fieldId, quint16 elementIndex, double value) {
    const auto it = m_columnByFieldId.constFind(fieldId);
    if (it == m_columnByFieldId.constEnd()) {
        return;
    }

    QVector<double>& column = m_columns[it.value()];
    // Index 0 restarts the array (elements come in order), so a departed
    // peer's values do not linger.
    if (elementIndex == 0) {
        column.clear();
    }
    if (elementIndex != column.size()) {
        // Out of order, or a gap. The router produces neither, so this means
        // the sample is not the shape assumed above; drop the column rather
        // than storing values against the wrong peer index.
        column.clear();
        return;
    }
    column.append(value);
}

QVector<HubPeer> HubPeerAccumulator::peers() const {
    if (m_columns.size() != kColumnCount) {
        return {};
    }

    // The shortest one-per-peer array (`mac` has six per peer), so a
    // mid-update read stays in bounds.
    int peerCount = m_columns.at(kChannel).size();
    for (int column :
        {int(kSourceId), int(kBootId), int(kLastSeenMs), int(kOnline), int(kRssi), int(kRttMs)}) {
        peerCount = qMin(peerCount, m_columns.at(column).size());
    }

    QVector<HubPeer> peers;
    peers.reserve(peerCount);
    for (int i = 0; i < peerCount; ++i) {
        HubPeer peer;
        peer.channel = quint8(m_columns.at(kChannel).at(i));
        peer.sourceId = quint32(m_columns.at(kSourceId).at(i));
        peer.bootId = quint32(m_columns.at(kBootId).at(i));
        peer.lastSeenAgeMs = quint32(m_columns.at(kLastSeenMs).at(i));
        peer.online = m_columns.at(kOnline).at(i) != 0.0;
        peer.rssi = qint8(m_columns.at(kRssi).at(i));
        peer.rttMs = quint32(m_columns.at(kRttMs).at(i));
        peer.mac = formatMac(m_columns.at(kMac), i);
        // boot_id lets MainWindow notice a reboot; never an address.
        peers.append(peer);
    }
    return peers;
}

void HubPeerAccumulator::clearSamples() {
    for (QVector<double>& column : m_columns) {
        column.clear();
    }
}

}  // namespace traceview
