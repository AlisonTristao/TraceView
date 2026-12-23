#pragma once

#include <QElapsedTimer>
#include <QVector>
#include <functional>

#include "devices/device.h"

namespace traceview {

// One serial port the OS lists, with the USB ids behind it (0 when it is not
// a USB port, and always on Android, where the port name carries them).
struct SerialPortEntry {
    SerialPortOption option;
    quint16 vendorId = 0;
    quint16 productId = 0;
};

// Asks the OS now. Slow enough on Windows (SetupAPI plus the registry) to
// stutter the UI when done several times a second: see recentSerialPorts().
QVector<SerialPortEntry> listSerialPorts();

// A list that is only read again once it is older than `maxAgeMs`.
class SerialPortCache {
public:
    SerialPortCache(std::function<QVector<SerialPortEntry>()> list, int maxAgeMs);
    const QVector<SerialPortEntry>& entries();

private:
    std::function<QVector<SerialPortEntry>()> m_list;
    int m_maxAgeMs;
    QVector<SerialPortEntry> m_entries;
    QElapsedTimer m_readAt;
};

// listSerialPorts() through one cache for the whole app, for whoever polls:
// the Home page's scan, automatic links and link probes. UI thread only.
const QVector<SerialPortEntry>& recentSerialPorts();

}  // namespace traceview
