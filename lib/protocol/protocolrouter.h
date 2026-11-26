#pragma once

#include <QObject>

#include "protocol/btpframe.h"
#include "protocol/telemetrysample.h"

namespace traceview {

// Dispatches validated frames by MessageType (model.md section 2) to one
// signal per channel. TELEMETRY gets its schema_version prefix split into a
// TelemetrySample; every other channel is forwarded as a raw BtpFrame.
class ProtocolRouter : public QObject {
    Q_OBJECT

public:
    struct Diagnostics {
        quint64 telemetryRouted = 0;
        quint64 logRouted = 0;
        quint64 commandRouted = 0;
        quint64 terminalRouted = 0;
        quint64 controlRouted = 0;
        quint64 telemetryDropped = 0;    // payload shorter than the 2-byte
                                         // schema_version prefix
        quint64 unknownTypeDropped = 0;  // Invalid or a reserved MessageType
    };

    explicit ProtocolRouter(QObject* parent = nullptr);

    const Diagnostics& diagnostics() const {
        return m_diagnostics;
    }

public slots:
    void onFrameReceived(const traceview::BtpFrame& frame);

signals:
    void telemetrySampleReceived(const traceview::TelemetrySample& sample);
    void logFrameReceived(const traceview::BtpFrame& frame);
    void commandFrameReceived(const traceview::BtpFrame& frame);
    void terminalFrameReceived(const traceview::BtpFrame& frame);
    void controlFrameReceived(const traceview::BtpFrame& frame);

private:
    Diagnostics m_diagnostics;
};

}  // namespace traceview
