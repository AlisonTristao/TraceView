#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <atomic>
#include <mutex>

#include "transport.h"

class QThread;
struct hid_device_;
typedef struct hid_device_ hid_device;

namespace traceview {

// One hidapi connection to the dongle's usb_hid BTP transport
// (fragmentation-and-transports.md section 3.3). open() takes a HID device
// path instead of a port and baud rate.
//
// hidapi has no waitable handle (still true in 0.15), so a reader thread
// polls hid_read_timeout() and queues dataReceived() back to this object's
// thread. write() runs on the caller's thread.
//
// Each report is [report_id][valid_length][up to 62 frame octets, zero
// padded]: a HID report always carries 63 octets, so the length tells data
// from padding. This class adds and strips both; dataReceived()/write() see
// only frame octets.
class UsbHidManager : public Transport {
    Q_OBJECT

public:
    // One enumerated HID device: `path` is what open() expects (hidapi's own
    // device path, platform-specific and not meant to be typed by a human);
    // `label` is what a picker combo should show instead.
    struct DeviceInfo {
        QString path;
        QString label;
    };

    // Every HID device the OS sees now. Not filtered by VID/PID: the dongle
    // still uses the arduino-esp32 default ids, so the user picks.
    static QVector<DeviceInfo> availableDevices();

    explicit UsbHidManager(QObject* parent = nullptr);
    ~UsbHidManager() override;

    // Closes any existing connection first, then opens the HID device at
    // `path`. Returns false and emits errorOccurred() on failure; emits
    // connectionStateChanged(true) on success.
    bool open(const QString& path);
    void close() override;

    bool isConnected() const override;
    QString path() const;

    // Writes one BTP frame (up to btp::kUsbHidMaxPayloadSize + header/CRC
    // octets -- btp::kUsbHidMaxFrameSize total). Returns false without
    // effect if not currently open, or if data is larger than one report can
    // carry -- callers (BtpSession in UsbHid mode) never produce an
    // oversized frame by construction, so this is a defensive check, not an
    // expected path.
    bool write(const QByteArray& data) override;

private:
    void readLoop();

    hid_device* m_handle = nullptr;
    // Guards m_handle between write() (UI thread) and the hid_close() at the
    // end of readLoop() (reader thread): an unplug mid-write would otherwise
    // let the reader close the handle while hid_write() is still using it.
    std::mutex m_handleMutex;
    QString m_path;
    QThread* m_thread = nullptr;
    // Set before the thread is asked to stop; readLoop() polls it between
    // hid_read_timeout() calls instead of blocking indefinitely, so close()
    // has a bounded wait instead of needing to interrupt a blocking read.
    std::atomic<bool> m_stopRequested{false};
    // Read from isConnected() (any thread) and written only by readLoop()
    // itself (true at the start, false right before it returns) -- m_handle
    // is touched by both open()/close() and the reader thread at different
    // times, so isConnected() reads this flag instead of racing on the
    // pointer.
    std::atomic<bool> m_connected{false};
};

}  // namespace traceview
