#include <QtTest/QtTest>

#include "updater/headlessupdate.h"

using namespace traceview;

class TestHeadlessUpdate : public QObject {
    Q_OBJECT
private slots:
    // The argument may only ever point at this computer.
    void acceptsOnlyLocalUrls_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("loopback") << "http://127.0.0.1:8000/releases" << true;
        QTest::newRow("localhost") << "http://localhost:8000/releases" << true;
        QTest::newRow("remote") << "http://example.com/releases" << false;
        QTest::newRow("remote https") << "https://example.com/releases" << false;
        QTest::newRow("loopback as user") << "http://127.0.0.1@example.com/" << false;
        QTest::newRow("loopback prefix") << "http://127.0.0.1.example.com/" << false;
        QTest::newRow("file") << "file:///tmp/releases" << false;
        QTest::newRow("empty") << "" << false;
    }
    void acceptsOnlyLocalUrls() {
        QFETCH(QString, url);
        QFETCH(bool, allowed);
        QCOMPARE(isAllowedHeadlessUpdateUrl(QUrl(url)), allowed);
    }
};

QTEST_MAIN(TestHeadlessUpdate)
#include "test_headlessupdate.moc"
