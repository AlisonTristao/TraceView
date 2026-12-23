// UsbHidManager over a fake hidapi: the functions below take the place of the
// library's (a linker prefers the executable's own symbols over a static
// archive's), so opening, losing and reopening a device can be driven without
// one plugged in.

#include <hidapi.h>

#include <QtTest>
#include <atomic>
#include <cstring>

#include "core/usbhidmanager.h"

using traceview::UsbHidManager;

namespace {
std::atomic<bool> g_unplugged{false};
std::atomic<int> g_reportsToSend{0};
std::atomic<int> g_openHandles{0};
char g_handle = 0;
}  // namespace

extern "C" {
int hid_init(void) {
    return 0;
}
hid_device_info* hid_enumerate(unsigned short, unsigned short) {
    return nullptr;
}
void hid_free_enumeration(hid_device_info*) {}
hid_device* hid_open_path(const char*) {
    ++g_openHandles;
    return reinterpret_cast<hid_device*>(&g_handle);
}
int hid_read_timeout(hid_device*, unsigned char* data, size_t length, int) {
    QThread::msleep(5);
    if (g_unplugged.load()) {
        return -1;
    }
    if (g_reportsToSend.load() <= 0) {
        return 0;
    }
    --g_reportsToSend;
    std::memset(data, 0, length);
    data[0] = 6;  // the vendor report id
    data[1] = 1;  // one valid octet
    data[2] = 'x';
    return int(length);
}
int hid_write(hid_device*, const unsigned char*, size_t length) {
    return int(length);
}
void hid_close(hid_device*) {
    --g_openHandles;
}
}

class TestUsbHidSession : public QObject {
    Q_OBJECT

private slots:
    void init();
    void closeReportsTheDropBeforeReturning();
    void reopeningDropsWhatTheOldReaderLeftBehind();
    void anUnpluggedDeviceIsReportedOnce();
};

void TestUsbHidSession::init() {
    g_unplugged = false;
    g_reportsToSend = 0;
}

void TestUsbHidSession::closeReportsTheDropBeforeReturning() {
    UsbHidManager manager;
    QSignalSpy states(&manager, &UsbHidManager::connectionStateChanged);
    QVERIFY(manager.open("fake"));
    manager.close();
    QCOMPARE(states.count(), 2);
    QCOMPARE(states.at(1).at(0).toBool(), false);
    QCOMPARE(g_openHandles.load(), 0);

    QTest::qWait(50);  // nothing more arrives late
    QCOMPARE(states.count(), 2);
}

void TestUsbHidSession::reopeningDropsWhatTheOldReaderLeftBehind() {
    UsbHidManager manager;
    QSignalSpy states(&manager, &UsbHidManager::connectionStateChanged);
    QSignalSpy data(&manager, &UsbHidManager::dataReceived);
    g_reportsToSend = 1;
    QVERIFY(manager.open("fake"));
    // Read by the reader thread, not yet delivered: no event loop runs here.
    while (g_reportsToSend.load() > 0) {
        QThread::msleep(1);
    }
    QThread::msleep(20);
    QVERIFY(manager.open("fake"));

    QTest::qWait(100);
    QCOMPARE(data.count(), 0);
    QCOMPARE(states.count(), 3);
    QCOMPARE(states.last().at(0).toBool(), true);
    QVERIFY(manager.isConnected());
}

void TestUsbHidSession::anUnpluggedDeviceIsReportedOnce() {
    UsbHidManager manager;
    QSignalSpy states(&manager, &UsbHidManager::connectionStateChanged);
    QSignalSpy errors(&manager, &UsbHidManager::errorOccurred);
    QVERIFY(manager.open("fake"));
    g_unplugged = true;
    QTRY_COMPARE(states.count(), 2);
    QCOMPARE(states.at(1).at(0).toBool(), false);
    QCOMPARE(errors.count(), 1);

    manager.close();
    QTest::qWait(50);
    QCOMPARE(states.count(), 2);
    QCOMPARE(errors.count(), 1);
}

QTEST_MAIN(TestUsbHidSession)
#include "test_usbhidsession.moc"
