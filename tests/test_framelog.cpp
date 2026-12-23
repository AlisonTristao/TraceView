#include <QApplication>
#include <QFileInfo>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QtTest>
#include <btp/codec.hpp>

#include "diagnostics/btpmonitortab.h"
#include "diagnostics/framelog.h"
#include "protocol/btpframe.h"

using namespace traceview;

namespace {

BtpFrame makeFrame(btp::MessageType type, quint32 sequence = 1) {
    BtpFrame frame;
    frame.type = type;
    frame.sourceId = 0x11223344;
    frame.sequence = sequence;
    frame.payload = QByteArrayLiteral("payload");
    return frame;
}

class TestFrameLog : public QObject {
    Q_OBJECT

private slots:
    void recordFrameAssignsMonotonicSeqAndStamps();
    void recordDecodeErrorIsFlaggedAndInbound();
    void ringDropsOldestPastCapacityAndSeqKeepsClimbing();
    void clearEmptiesAndEmits();
    void aFullLogAnnouncesTheLeavingRowBeforeMoving();
    void aFailedExportSaysSo();
};

void TestFrameLog::recordFrameAssignsMonotonicSeqAndStamps() {
    FrameLog log;
    QSignalSpy spy(&log, &FrameLog::entryAdded);

    log.recordFrame(FrameDirection::Outbound, QStringLiteral("dev-1"), QStringLiteral("Robot 1"),
                    makeFrame(btp::MessageType::Control));
    log.recordFrame(FrameDirection::Inbound, QStringLiteral("dev-1"), QStringLiteral("Robot 1"),
                    makeFrame(btp::MessageType::Telemetry));

    QCOMPARE(log.entries().size(), 2);
    QCOMPARE(log.entries().at(0).seq, quint64(1));
    QCOMPARE(log.entries().at(1).seq, quint64(2));
    QCOMPARE(log.entries().at(0).direction, FrameDirection::Outbound);
    QCOMPARE(log.entries().at(1).frame.type, btp::MessageType::Telemetry);
    QVERIFY(log.entries().at(0).wallClock.isValid());
    QVERIFY(!log.entries().at(0).decodeError);
    QCOMPARE(spy.count(), 2);
}

void TestFrameLog::recordDecodeErrorIsFlaggedAndInbound() {
    FrameLog log;
    log.recordDecodeError(QStringLiteral("dev-1"), QStringLiteral("Robot 1"),
                          QStringLiteral("CRC mismatch"));

    QCOMPARE(log.entries().size(), 1);
    const FrameLogEntry& e = log.entries().first();
    QVERIFY(e.decodeError);
    QCOMPARE(e.errorText, QStringLiteral("CRC mismatch"));
    QCOMPARE(e.direction, FrameDirection::Inbound);
}

void TestFrameLog::ringDropsOldestPastCapacityAndSeqKeepsClimbing() {
    FrameLog log;
    const int extra = 10;
    for (int i = 0; i < FrameLog::kCapacity + extra; ++i) {
        log.recordFrame(FrameDirection::Inbound, QStringLiteral("dev"), QStringLiteral("Dev"),
                        makeFrame(btp::MessageType::Log, quint32(i)));
    }

    QCOMPARE(log.entries().size(), FrameLog::kCapacity);
    // seq is never reused: the oldest survivor is the (extra+1)-th frame ever
    // recorded, seq == extra + 1.
    QCOMPARE(log.entries().first().seq, quint64(extra + 1));
    QCOMPARE(log.entries().last().seq, quint64(FrameLog::kCapacity + extra));
}

void TestFrameLog::clearEmptiesAndEmits() {
    FrameLog log;
    QSignalSpy spy(&log, &FrameLog::cleared);

    log.clear();
    QCOMPARE(spy.count(), 0);

    log.recordFrame(FrameDirection::Inbound, QStringLiteral("d"), QStringLiteral("D"),
                    makeFrame(btp::MessageType::Control));
    log.clear();
    QCOMPARE(spy.count(), 1);
    QVERIFY(log.entries().isEmpty());
}

void TestFrameLog::aFullLogAnnouncesTheLeavingRowBeforeMoving() {
    FrameLog log;
    for (int i = 0; i < FrameLog::kCapacity; ++i) {
        log.recordFrame(FrameDirection::Inbound, QStringLiteral("dev"), QStringLiteral("Dev"),
                        makeFrame(btp::MessageType::Log, quint32(i)));
    }
    FrameTableModel model(&log);
    QStringList before, after;
    const auto firstAndLast = [&model] {
        const int last = model.rowCount() - 1;
        return QStringList{model.data(model.index(0, FrameTableModel::SeqColumn)).toString(),
                           model.data(model.index(last, FrameTableModel::SeqColumn)).toString()};
    };
    connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this, [&] { before = firstAndLast(); });
    connect(&model, &QAbstractItemModel::rowsRemoved, this, [&] { after = firstAndLast(); });
    log.recordFrame(FrameDirection::Inbound, QStringLiteral("dev"), QStringLiteral("Dev"),
                    makeFrame(btp::MessageType::Log, 0));
    const QString last = QString::number(FrameLog::kCapacity);
    QCOMPARE(before, (QStringList{QStringLiteral("1"), last}));
    QCOMPARE(after, (QStringList{QStringLiteral("2"), last}));
}

void TestFrameLog::aFailedExportSaysSo() {
    FrameLog log;
    log.recordFrame(FrameDirection::Inbound, QStringLiteral("d"), QStringLiteral("D"),
                    makeFrame(btp::MessageType::Control));
    BtpMonitorTab tab(&log, [](const QString&) { return QString(); });
    QStringList warnings;
    QTimer closer;
    connect(&closer, &QTimer::timeout, this, [&warnings] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            warnings << box->text();
            box->accept();
        }
    });
    closer.start(10);

    QTemporaryDir folder;
    tab.exportTo(folder.filePath(QStringLiteral("frames.jsonl")));
    QVERIFY(QFileInfo::exists(folder.filePath(QStringLiteral("frames.jsonl"))));
    QTest::qWait(50);
    QVERIFY(warnings.isEmpty());

    tab.exportTo(folder.filePath(QStringLiteral("missing/frames.jsonl")));
    QCOMPARE(warnings.size(), 1);
    QVERIFY(warnings.first().contains(QStringLiteral("frames.jsonl")));
}

}  // namespace

QTEST_MAIN(TestFrameLog)
#include "test_framelog.moc"
