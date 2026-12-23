#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <btp/fragmentation.hpp>

#include "btppeer.h"
#include "protocol/btpbackend.h"
#include "protocol/manifeststore.h"
#include "protocol/monotonicclock.h"

using namespace traceview;

namespace {

// The first fragment of a sample whose rest never comes.
void feedFirstFragment(BtpBackend& backend) {
    static quint32 sequence = 100000;
    const QByteArray sample(300, 'x');
    btp::Header header{};
    header.type = btp::MessageType::Telemetry;
    header.source_id = 0x0A0B0C0D;
    header.boot_id = 1;
    header.sequence = sequence++;
    header.object_id = 1;
    btp::Frame fragment;
    QCOMPARE(btp::make_fragment(header,
                                {reinterpret_cast<const std::uint8_t*>(sample.constData()),
                                 std::size_t(sample.size())},
                                btp::kEspNowTransport, 0, &fragment),
             btp::Error::Ok);
    std::uint8_t frame[btp::kEspNowMaxFrameSize];
    std::size_t size = 0;
    QCOMPARE(btp::encode(fragment, btp::kEspNowTransport, frame, sizeof(frame), &size),
             btp::Error::Ok);
    backend.feedBytes(BtpPeer::wireBytes(frame, size));
}

}  // namespace

// The catalog across sessions, end to end: a BtpBackend against a real BTP
// node that reboots, is reflashed, or is swapped for another one.
class TestBtpCatalogSession : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void aManifestLostAfterAReflashIsAskedAgain();
    void aTopicRemovedByTheNewFirmwareLeavesTheList();
    void anotherRobotOnTheSameLinkReplacesTheList();
    void aRestartedDongleIsSubscribedWithItsNewBoot();
    void aRobotThatCannotSendItsCatalogStaysConnected();
    void aNewFirmwareVersionReachesTheCacheWithTheSameTopics();
    void aCacheThatCannotBeWrittenIsReportedOnce();
    void unfinishedTelemetryDoesNotKeepTheCatalogOut();
    void telemetryAloneKeepsTheSessionAlive();

private:
    static QStringList topicNames(const BtpBackend& backend) {
        QStringList names;
        for (const CatalogTopicInfo& topic : backend.catalogTopics()) {
            names.append(topic.name);
        }
        names.sort();
        return names;
    }

    QTemporaryDir m_dir;
};

void TestBtpCatalogSession::initTestCase() {
    ManifestStore::instance().setDirectory(m_dir.path());
}

void TestBtpCatalogSession::init() {
    ManifestStore::instance().clear();
}

void TestBtpCatalogSession::aManifestLostAfterAReflashIsAskedAgain() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer::Spec spec;
    BtpPeer robot(backend, spec);
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend).size(), 2);

    backend.onTransportConnectionChanged(false);
    spec.boot = 2;
    spec.topics = 3;
    robot.powerOn(spec);
    robot.manifestsToDrop = 1;
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend).size(), 3);
}

void TestBtpCatalogSession::aTopicRemovedByTheNewFirmwareLeavesTheList() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer::Spec spec;
    spec.topics = 3;
    BtpPeer robot(backend, spec);
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend).size(), 3);

    backend.onTransportConnectionChanged(false);
    spec.boot = 2;
    spec.topics = 1;
    robot.powerOn(spec);
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend), QStringList({"topic0"}));
}

void TestBtpCatalogSession::anotherRobotOnTheSameLinkReplacesTheList() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer::Spec spec;
    spec.prefix = "a";
    BtpPeer robot(backend, spec);
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend), QStringList({"a0", "a1"}));

    backend.onTransportConnectionChanged(false);
    spec.source = 0x0B0B0B0B;
    spec.prefix = "b";
    robot.powerOn(spec);
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend), QStringList({"b0", "b1"}));
}

// Same firmware, so the catalog is not asked for again, but every
// subscription is addressed to a boot_id.
void TestBtpCatalogSession::aRestartedDongleIsSubscribedWithItsNewBoot() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::Console);
    BtpPeer::Spec spec;
    BtpPeer dongle(backend, spec);
    QSignalSpy status(&backend, &Backend::statusMessage);
    const auto granted = [&] {
        const auto topics = backend.subscriptions();
        return topics.size() == 1 && topics.at(0).subscriptionId != 0;
    };
    backend.addSubscriber(spec.source, 1, 10000);
    backend.onTransportConnectionChanged(true);
    QTRY_VERIFY(granted());

    backend.onTransportConnectionChanged(false);
    spec.boot = 2;
    dongle.powerOn(spec);
    const int requests = dongle.manifestRequests;
    backend.onTransportConnectionChanged(true);
    QTRY_VERIFY(granted());
    QCOMPARE(dongle.manifestRequests, requests);
    for (const QList<QVariant>& call : status) {
        QVERIFY2(!call.at(0).toString().contains(QStringLiteral("rejected")),
                 qPrintable(call.at(0).toString()));
    }
}

// Its answer never leaves (too big for its buffer, say). The session still has
// to live on the answers it does send.
void TestBtpCatalogSession::aRobotThatCannotSendItsCatalogStaysConnected() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer robot(backend, {});
    robot.manifestsToDrop = 1000;
    QSignalSpy lost(&backend, &Backend::sessionRecoveryNeeded);
    backend.onTransportConnectionChanged(true);
    QTest::qWait(6500);  // past the 5 s session watchdog
    QCOMPARE(lost.count(), 0);
}

// The topics are the same, so the robot answers NOT_MODIFIED, but the version
// and name shown while it is offline come from the cache.
void TestBtpCatalogSession::aNewFirmwareVersionReachesTheCacheWithTheSameTopics() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer::Spec spec;
    BtpPeer robot(backend, spec);
    const auto cachedVersion = [&] {
        QVector<CatalogTopicInfo> topics;
        QVector<DeviceInfoRecord> info;
        if (!BtpBackend::cachedDescription(spec.source, &topics, &info) || topics.size() != 2) {
            return QString();
        }
        return info.value(0).value;
    };
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(cachedVersion(), QStringLiteral("1.0"));

    backend.onTransportConnectionChanged(false);
    spec.boot = 2;
    spec.firmware = "2.0";
    robot.powerOn(spec);
    const int sent = robot.manifestsSent;
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(cachedVersion(), QStringLiteral("2.0"));
    QCOMPARE(robot.manifestsSent, sent);  // no whole catalog for it

    ManifestStore::instance().setDirectory(m_dir.path());  // forgets the copy in memory
    QCOMPARE(cachedVersion(), QStringLiteral("2.0"));
}

void TestBtpCatalogSession::aCacheThatCannotBeWrittenIsReportedOnce() {
    QFile blocker(m_dir.filePath(QStringLiteral("not-a-folder")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    ManifestStore::instance().setDirectory(blocker.fileName() + QStringLiteral("/manifests"));

    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer::Spec spec;
    BtpPeer robot(backend, spec);
    QSignalSpy status(&backend, &Backend::statusMessage);
    const auto reports = [&] {
        int count = 0;
        for (const QList<QVariant>& call : status) {
            count += call.at(0).toString().contains(QStringLiteral("not-a-folder")) ? 1 : 0;
        }
        return count;
    };
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend).size(), 2);
    QCOMPARE(reports(), 1);

    backend.onTransportConnectionChanged(false);
    spec.topics = 3;
    robot.powerOn(spec);
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend).size(), 3);
    QCOMPARE(reports(), 1);
    ManifestStore::instance().setDirectory(m_dir.path());
}

// Fragmented samples whose rest was lost, one after another. They must not
// take the room the catalog, also in fragments, is put together in.
void TestBtpCatalogSession::unfinishedTelemetryDoesNotKeepTheCatalogOut() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    BtpPeer robot(backend, {});

    QTimer telemetry;
    connect(&telemetry, &QTimer::timeout, this, [&] { feedFirstFragment(backend); });
    telemetry.start(50);
    backend.onTransportConnectionChanged(true);
    feedFirstFragment(backend);
    feedFirstFragment(backend);
    QTRY_COMPARE(topicNames(backend).size(), 2);
}

void TestBtpCatalogSession::telemetryAloneKeepsTheSessionAlive() {
    BtpBackend backend(btp::kSerialTransport, BtpBackend::SessionStartMode::DirectBtp);
    auto robot = std::make_unique<BtpPeer>(backend, BtpPeer::Spec{});
    backend.onTransportConnectionChanged(true);
    QTRY_COMPARE(topicNames(backend).size(), 2);
    robot.reset();  // answers nothing from here on

    QSignalSpy failed(&backend, &Backend::sessionRecoveryNeeded);
    qint64 now = MonotonicClock::nowMs();
    MonotonicClock::setSource([&now] { return now; });
    const auto restoreClock = qScopeGuard([] { MonotonicClock::setSource({}); });
    for (int i = 0; i < 8; ++i) {
        now += 3000;
        feedFirstFragment(backend);
        QTest::qWait(300);
    }
    QCOMPARE(failed.size(), 0);

    now += 60000;
    QTRY_COMPARE(failed.size(), 1);
}

QTEST_MAIN(TestBtpCatalogSession)
#include "test_btpcatalogsession.moc"
