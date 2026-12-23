#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "btppeer.h"
#include "protocol/btpbackend.h"
#include "protocol/manifeststore.h"

using namespace traceview;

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

QTEST_MAIN(TestBtpCatalogSession)
#include "test_btpcatalogsession.moc"
