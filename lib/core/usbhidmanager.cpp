#include "usbhidmanager.h"

#include <hidapi.h>

#include <QThread>
#include <cstring>

#include "core/applog.h"

namespace traceview {

namespace {

// "usb_hid" transport profile (BTP/docs/fragmentation-and-transports.md
// section 3.3):
// one physical HID report is 64 octets total -- 1 Report ID octet plus 63
// data octets declared by the firmware's USBHIDVendor descriptor. Report ID
// matches arduino-esp32's fixed HID_REPORT_ID_VENDOR (USBHID.h enum), the
// vendor interface's only report id.
constexpr unsigned char kReportId = 6;
constexpr int kReportDataSize = 63;                     // matches USBHIDVendor(63, ...)
constexpr int kReportBufferSize = 1 + kReportDataSize;  // report id + data
constexpr int kReadTimeoutMs = 100;                     // short poll, see class comment

}  // namespace

QVector<UsbHidManager::DeviceInfo> UsbHidManager::availableDevices() {
    QVector<DeviceInfo> devices;
    if (hid_init() != 0) {
        return devices;
    }
    hid_device_info* root = hid_enumerate(0x0, 0x0);
    for (hid_device_info* info = root; info != nullptr; info = info->next) {
        DeviceInfo device;
        device.path = QString::fromLocal8Bit(info->path);

        const QString manufacturer = info->manufacturer_string
                                         ? QString::fromWCharArray(info->manufacturer_string)
                                         : QString();
        const QString product =
            info->product_string ? QString::fromWCharArray(info->product_string) : QString();
        QString label = QString("%1:%2")
                            .arg(QString::number(info->vendor_id, 16).rightJustified(4, '0'))
                            .arg(QString::number(info->product_id, 16).rightJustified(4, '0'));
        const QString name = QString("%1 %2").arg(manufacturer, product).trimmed();
        if (!name.isEmpty()) {
            label += QString::fromUtf8(" \xE2\x80\x94 ") + name;  // " — "
        }
        device.label = label;
        devices.append(device);
    }
    hid_free_enumeration(root);
    return devices;
}

UsbHidManager::UsbHidManager(QObject* parent) : Transport(parent) {}

UsbHidManager::~UsbHidManager() {
    close();
}

bool UsbHidManager::open(const QString& path) {
    close();
    qCInfo(lcUsbHid) << "opening" << path;

    if (path.isEmpty() || hid_init() != 0) {
        qCWarning(lcUsbHid) << "open failed: empty path or hid_init() error";
        return false;
    }

    const QByteArray pathBytes = path.toLocal8Bit();
    hid_device* handle = hid_open_path(pathBytes.constData());
    if (!handle) {
        qCWarning(lcUsbHid) << "hid_open_path failed for" << path;
        emit errorOccurred(tr("Could not open HID device: %1").arg(path));
        return false;
    }

    m_handle = handle;
    m_path = path;
    m_stopRequested.store(false);

    m_thread = QThread::create([this, session = m_session]() { readLoop(session); });
    m_connected.store(true);
    m_thread->start();

    qCInfo(lcUsbHid) << "opened" << path;
    m_reportedOpen = true;
    emit connectionStateChanged(true);
    return true;
}

void UsbHidManager::close() {
    if (!m_thread) {
        return;  // never opened, or already fully closed
    }
    qCInfo(lcUsbHid) << "closing" << m_path;
    m_stopRequested.store(true);
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
    m_path.clear();
    ++m_session;
    reportClosed();
}

void UsbHidManager::reportClosed() {
    if (!m_reportedOpen) {
        return;
    }
    m_reportedOpen = false;
    emit connectionStateChanged(false);
}

void UsbHidManager::postFromReader(quint64 session, std::function<void()> action) {
    QMetaObject::invokeMethod(
        this,
        [this, session, action = std::move(action)]() {
            if (session == m_session) {
                action();
            }
        },
        Qt::QueuedConnection);
}

bool UsbHidManager::isConnected() const {
    return m_connected.load();
}

QString UsbHidManager::path() const {
    return m_path;
}

bool UsbHidManager::write(const QByteArray& data) {
    if (!isConnected()) {
        return false;
    }
    // kReportDataSize - 1: one of the 63 data octets is this session's own
    // valid-length prefix (see the class comment) -- BtpSession built with
    // btp::kUsbHidTransport never produces a frame larger than
    // btp::kUsbHidMaxFrameSize (62) by construction, so this is a defensive
    // check, not an expected path.
    if (data.size() > kReportDataSize - 1) {
        return false;
    }

    unsigned char buffer[kReportBufferSize] = {0};
    buffer[0] = kReportId;
    buffer[1] = static_cast<unsigned char>(data.size());
    if (!data.isEmpty()) {
        std::memcpy(buffer + 2, data.constData(), static_cast<std::size_t>(data.size()));
    }

    const std::lock_guard<std::mutex> lock(m_handleMutex);
    if (!m_handle || !isConnected()) {
        return false;  // the reader closed the handle after the check above
    }
    const int written = hid_write(m_handle, buffer, sizeof(buffer));
    return written == static_cast<int>(sizeof(buffer));
}

void UsbHidManager::readLoop(quint64 session) {
    unsigned char buffer[kReportBufferSize];
    bool deviceLost = false;
    while (!m_stopRequested.load()) {
        const int result = hid_read_timeout(m_handle, buffer, sizeof(buffer), kReadTimeoutMs);
        if (result < 0) {
            qCWarning(lcUsbHid) << "read error on" << m_path << "-- treating as disconnect";
            deviceLost = true;
            break;
        }
        if (result < 2) {
            // 0 = timeout, nothing to do; 1 = a malformed report shorter
            // than [report_id][valid_length] -- either way, loop again.
            continue;
        }
        // buffer[0] is the report id (hidapi includes it on read for a
        // numbered-report device, which this one is); buffer[1] is this
        // session's own valid-length prefix, the rest is zero padding.
        const int validLength = std::min<int>(buffer[1], kReportDataSize - 1);
        if (validLength > 0) {
            const QByteArray data(reinterpret_cast<const char*>(buffer + 2), validLength);
            postFromReader(session, [this, data] { emit dataReceived(data); });
        }
    }

    // hid_close() from a different thread than the one blocked inside
    // hid_read_timeout() is not fully safe on the Windows backend (CancelIo
    // vs CancelIoEx) -- closing here, from the same thread that was doing
    // the reading, and only after the loop above has already returned,
    // avoids that race entirely (see UsbHidManager class comment / session
    // notes on hidapi pitfalls).
    m_connected.store(false);
    {
        const std::lock_guard<std::mutex> lock(m_handleMutex);
        hid_close(m_handle);
        m_handle = nullptr;
    }
    // Only after isConnected() reads false. A requested stop is reported by
    // close() itself.
    if (deviceLost) {
        postFromReader(session, [this, session] {
            emit errorOccurred(tr("HID device disconnected"));
            if (session == m_session) {  // a listener may have reopened
                reportClosed();
            }
        });
    }
}

}  // namespace traceview
