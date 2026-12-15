#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QtGlobal>

#include "protocol/btpframe.h"

namespace traceview {

// One captured frame or decode failure. `frame` is as BtpSession saw it (a
// channel-B payload is still ciphertext; the Decrypt box opens it). With
// `decodeError`, only `errorText` is meaningful.
struct FrameLogEntry {
    quint64 seq = 0;  // monotonic, assigned by FrameLog; never reused
    QDateTime wallClock;
    FrameDirection direction = FrameDirection::Inbound;
    QString deviceId;
    QString deviceName;
    BtpFrame frame;
    bool decodeError = false;
    QString errorText;
};

}  // namespace traceview

Q_DECLARE_METATYPE(traceview::FrameLogEntry)
