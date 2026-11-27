#pragma once

#include <QHash>
#include <QString>
#include <QVector>
#include <QtGlobal>

#include "devices/device.h"
#include "telemetry/telemetrybinding.h"

namespace traceview {

// Reassembles the dongle's `hub.peers` topic into HubPeer rows.
//
// The topic is six parallel arrays (bally_dongle DonglePublisher.h) that
// arrive one element per fieldSample(), so rows are accumulated. Pure, for
// tests/test_hubpeeraccumulator.cpp; MainWindow resolves the topic and
// subscribes.
class HubPeerAccumulator {
public:
    // Matched by name, never id: ids are the dongle's to renumber.
    static QVector<QString> fieldNames();

    // False unless every fieldNames() entry is present.
    bool resolve(const QHash<quint16, QString>& fieldIdToName);
    bool isResolved() const {
        return !m_columnByFieldId.isEmpty();
    }

    // One TelemetryFieldRouter emission. Ignores a field id that isn't part
    // of this topic's schema.
    void append(quint16 fieldId, quint16 elementIndex, double value);

    // Whatever has been accumulated so far, as complete rows. Empty until a
    // first full sample has arrived.
    QVector<HubPeer> peers() const;

    // Forgets the accumulated sample but keeps the resolved field mapping --
    // what a session drop calls for, since the schema survives it.
    void clearSamples();

private:
    QHash<quint16, int> m_columnByFieldId;  // wire field id -> index into m_columns
    QVector<QVector<double>> m_columns;     // one per fieldNames() entry
};

}  // namespace traceview
