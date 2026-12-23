#include "core/serialportlist.h"

#include <utility>

#ifdef Q_OS_ANDROID
#include "core/androidusbserialtransport.h"
#else
#include <QSerialPortInfo>

#include "core/serialmanager.h"
#endif

namespace traceview {

namespace {
// Below the shortest polling interval that has to see a change (the Home
// page's 2 s), above the 1 s tick the automatic links run on.
constexpr int kRecentMaxAgeMs = 1500;
}  // namespace

QVector<SerialPortEntry> listSerialPorts() {
    QVector<SerialPortEntry> entries;
#ifdef Q_OS_ANDROID
    const QVector<SerialPortOption> ports = AndroidUsbSerialTransport::availablePorts();
    for (const SerialPortOption& port : ports) {
        entries.append({port, 0, 0});
    }
#else
    const QList<QSerialPortInfo> infos = QSerialPortInfo::availablePorts();
    const QHash<QString, QString> products = SerialManager::portProductNames();
    entries.reserve(infos.size());
    for (const QSerialPortInfo& info : infos) {
        const QString name = info.portName();
        if (SerialManager::isDuplicateDialInPort(name)) {
            continue;
        }
        const QString product = products.value(name);
        entries.append({{name, serialPortLabel(name, product), product},
                        info.vendorIdentifier(),
                        info.productIdentifier()});
    }
#endif
    return entries;
}

SerialPortCache::SerialPortCache(std::function<QVector<SerialPortEntry>()> list, int maxAgeMs)
    : m_list(std::move(list)), m_maxAgeMs(maxAgeMs) {}

const QVector<SerialPortEntry>& SerialPortCache::entries() {
    if (!m_readAt.isValid() || m_readAt.elapsed() > m_maxAgeMs) {
        m_entries = m_list();
        m_readAt.start();
    }
    return m_entries;
}

const QVector<SerialPortEntry>& recentSerialPorts() {
    static SerialPortCache cache(&listSerialPorts, kRecentMaxAgeMs);
    return cache.entries();
}

}  // namespace traceview
