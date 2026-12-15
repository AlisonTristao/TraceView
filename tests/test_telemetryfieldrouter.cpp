#include <QtTest>

#include "protocol/telemetryfieldrouter.h"

using traceview::registerBallySoftwareCatalog;
using traceview::TelemetryCatalog;
using traceview::TelemetryFieldBinding;
using traceview::TelemetryFieldRouter;
using traceview::TelemetrySample;

namespace {

constexpr quint32 kSourceId = 0x11223344;

// protocol.test payload, matching BTP's canonical
// test-vectors/v1/valid/protocol_test.json: counter=0x01020304,
// value=float32 bits 0x3F0D0A00 -- deliberately contains 0x00, LF (0x0A) and
// CR (0x0D) inside the body, demonstrating those bytes carry no delimiter
// meaning here.
TelemetrySample protocolTestSample(quint64 timestampUs) {
    TelemetrySample sample;
    sample.sourceId = kSourceId;
    sample.bootId = 1;
    sample.sequence = 1;
    sample.timestampUs = timestampUs;
    sample.topicId = 0x0001;
    sample.schemaVersion = 1;
    sample.payload = QByteArray::fromHex(
        "04030201"
        "000a0d3f");
    return sample;
}

class TestTelemetryFieldRouter : public QObject {
    Q_OBJECT

private slots:
    void twoSubscribersBothReceiveTheSameField();
    void timestampTravelsUnmodified();
    void sampleDecodedFollowsTheLastField();
    void unknownSchemaIsCountedAndNotDelivered();
    void malformedPayloadIsCountedAndNotDelivered();
    void utf8TopicPublishesWholeText();
    void invalidUtf8IsRejected();
    void opaqueBytesTopicPublishesRawBody();
    void arraysArriveWholeAndLongOnesAreNotFannedOut();
};

void TestTelemetryFieldRouter::twoSubscribersBothReceiveTheSameField() {
    TelemetryCatalog catalog;
    registerBallySoftwareCatalog(catalog, kSourceId);
    TelemetryFieldRouter router(&catalog);

    // Two widgets can consume the same field: two connections to the
    // signal, each standing in for a widget reading field 1.
    QVector<double> subscriberA;
    QVector<double> subscriberB;
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding& binding, quint64, double value) {
                if (binding.fieldId == 1)
                    subscriberA.append(value);
            });
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding& binding, quint64, double value) {
                if (binding.fieldId == 1)
                    subscriberB.append(value);
            });

    router.onTelemetrySample(protocolTestSample(1000));

    QCOMPARE(subscriberA.size(), 1);
    QCOMPARE(subscriberB.size(), 1);
    QCOMPARE(subscriberA.first(), subscriberB.first());
    QVERIFY(qFuzzyCompare(subscriberA.first(), double(0x01020304)));
}

void TestTelemetryFieldRouter::timestampTravelsUnmodified() {
    TelemetryCatalog catalog;
    registerBallySoftwareCatalog(catalog, kSourceId);
    TelemetryFieldRouter router(&catalog);

    // The origin timestamp_us reaches the subscriber exactly, never replaced
    // by arrival time (model.md section 4).
    quint64 observedTimestamp = 0;
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding& binding, quint64 timestampUs, double) {
                if (binding.fieldId == 1)
                    observedTimestamp = timestampUs;
            });

    router.onTelemetrySample(protocolTestSample(0x0102030405060708ULL));

    QCOMPARE(observedTimestamp, quint64(0x0102030405060708ULL));
}

void TestTelemetryFieldRouter::sampleDecodedFollowsTheLastField() {
    TelemetryCatalog catalog;
    registerBallySoftwareCatalog(catalog, kSourceId);
    TelemetryFieldRouter router(&catalog);

    // The script bridge emits a sample whole on sampleDecoded(): it must come
    // once, after every fieldSample() of that sample, with its ids and time.
    QStringList events;
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding& binding, quint64, double) {
                events.append(QStringLiteral("field %1").arg(binding.fieldId));
            });
    connect(&router, &TelemetryFieldRouter::sampleDecoded, &router,
            [&](quint32 sourceId, quint16 topicId, quint64 timestampUs) {
                QCOMPARE(sourceId, kSourceId);
                QCOMPARE(topicId, quint16(0x0001));
                QCOMPARE(timestampUs, quint64(4242));
                events.append(QStringLiteral("done"));
            });

    router.onTelemetrySample(protocolTestSample(4242));
    QCOMPARE(events, QStringList({"field 1", "field 2", "done"}));

    // A sample that fails to decode is not "done".
    events.clear();
    TelemetrySample bad = protocolTestSample(1);
    bad.payload = QByteArray::fromHex("0102");
    router.onTelemetrySample(bad);
    QVERIFY(events.isEmpty());
}

void TestTelemetryFieldRouter::unknownSchemaIsCountedAndNotDelivered() {
    TelemetryCatalog catalog;  // empty -- nothing registered
    TelemetryFieldRouter router(&catalog);

    bool delivered = false;
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding&, quint64, double) { delivered = true; });

    router.onTelemetrySample(protocolTestSample(1000));

    QVERIFY(!delivered);
    QCOMPARE(router.diagnostics().schemaUnknown, quint64(1));
    QCOMPARE(router.diagnostics().samplesDecoded, quint64(0));
}

void TestTelemetryFieldRouter::malformedPayloadIsCountedAndNotDelivered() {
    TelemetryCatalog catalog;
    registerBallySoftwareCatalog(catalog, kSourceId);
    TelemetryFieldRouter router(&catalog);

    bool delivered = false;
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding&, quint64, double) { delivered = true; });

    TelemetrySample sample = protocolTestSample(1000);
    sample.payload = QByteArray::fromHex("0102");  // far too short for the schema
    router.onTelemetrySample(sample);

    QVERIFY(!delivered);
    QCOMPARE(router.diagnostics().decodeErrors, quint64(1));
}

void TestTelemetryFieldRouter::utf8TopicPublishesWholeText() {
    TelemetryCatalog catalog;
    traceview::TelemetryTopicSchema schema;
    schema.sourceId = kSourceId;
    schema.topicId = 3;
    schema.schemaVersion = 1;
    schema.name = QStringLiteral("system.monitor");
    schema.encoding = traceview::TelemetryEncoding::Utf8;
    catalog.registerSchema(schema);
    TelemetryFieldRouter router(&catalog);

    QString delivered;
    quint64 deliveredTimestamp = 0;
    connect(&router, &TelemetryFieldRouter::textSample, &router,
            [&](quint32 sourceId, quint16 topicId, quint64 timestampUs, const QString& text) {
                QCOMPARE(sourceId, kSourceId);
                QCOMPARE(topicId, quint16(3));
                deliveredTimestamp = timestampUs;
                delivered = text;
            });

    TelemetrySample sample;
    sample.sourceId = kSourceId;
    sample.topicId = 3;
    sample.schemaVersion = 1;
    sample.timestampUs = 123456;
    sample.payload = QString::fromUtf8("CPU  PRO: 12,3%\nmemÃƒÂ³ria: ÃƒÂ³tima").toUtf8();
    router.onTelemetrySample(sample);

    QCOMPARE(delivered, QString::fromUtf8("CPU  PRO: 12,3%\nmemÃƒÂ³ria: ÃƒÂ³tima"));
    QCOMPARE(deliveredTimestamp, quint64(123456));
    QCOMPARE(router.diagnostics().samplesDecoded, quint64(1));
    QCOMPARE(router.diagnostics().decodeErrors, quint64(0));
}

void TestTelemetryFieldRouter::invalidUtf8IsRejected() {
    TelemetryCatalog catalog;
    traceview::TelemetryTopicSchema schema;
    schema.sourceId = kSourceId;
    schema.topicId = 3;
    schema.schemaVersion = 1;
    schema.encoding = traceview::TelemetryEncoding::Utf8;
    catalog.registerSchema(schema);
    TelemetryFieldRouter router(&catalog);

    bool delivered = false;
    connect(&router, &TelemetryFieldRouter::textSample, &router,
            [&](quint32, quint16, quint64, const QString&) { delivered = true; });

    TelemetrySample sample;
    sample.sourceId = kSourceId;
    sample.topicId = 3;
    sample.schemaVersion = 1;
    sample.payload = QByteArray::fromHex("c328");  // invalid two-byte sequence
    router.onTelemetrySample(sample);

    QVERIFY(!delivered);
    QCOMPARE(router.diagnostics().decodeErrors, quint64(1));
    QCOMPARE(router.diagnostics().samplesDecoded, quint64(0));
}

void TestTelemetryFieldRouter::opaqueBytesTopicPublishesRawBody() {
    TelemetryCatalog catalog;
    traceview::TelemetryTopicSchema schema;
    schema.sourceId = kSourceId;
    schema.topicId = 0x0202;
    schema.schemaVersion = 2;
    schema.name = QStringLiteral("camera.matrix");
    schema.encoding = traceview::TelemetryEncoding::OpaqueBytes;
    catalog.registerSchema(schema);
    TelemetryFieldRouter router(&catalog);

    QByteArray delivered;
    quint64 deliveredTimestamp = 0;
    connect(&router, &TelemetryFieldRouter::binarySample, &router,
            [&](quint32 sourceId, quint16 topicId, quint64 timestampUs, quint8 fragmentCount,
                const QByteArray& body, quint16 schemaVersion) {
                QCOMPARE(sourceId, kSourceId);
                QCOMPARE(topicId, quint16(0x0202));
                QCOMPARE(fragmentCount, quint8(3));
                QCOMPARE(schemaVersion, quint16(2));
                deliveredTimestamp = timestampUs;
                delivered = body;
            });

    TelemetrySample sample;
    sample.sourceId = kSourceId;
    sample.topicId = 0x0202;
    sample.schemaVersion = 2;
    sample.fragmentCount = 3;
    sample.timestampUs = 123456;
    // A tiny packed-bitmap document -- this layer never interprets it, only
    // hands over the raw bytes; TextBoardWidget::unpackBinaryMatrix() is
    // what knows the versioned matrix shape.
    sample.payload = QByteArray::fromHex("0202040173");
    router.onTelemetrySample(sample);

    QCOMPARE(delivered, QByteArray::fromHex("0202040173"));
    QCOMPARE(deliveredTimestamp, quint64(123456));
    QCOMPARE(router.diagnostics().samplesDecoded, quint64(1));
    QCOMPARE(router.diagnostics().decodeErrors, quint64(0));
}

// A TraceKit stream topic: seq (u32), rate (u32), samples (i16[<=N]).
traceview::TelemetryTopicSchema streamSchema() {
    traceview::TelemetryTopicSchema schema;
    schema.sourceId = kSourceId;
    schema.topicId = 0x0101;
    schema.schemaVersion = 1;
    schema.name = QStringLiteral("audio.pcm");
    schema.encoding = traceview::TelemetryEncoding::PackedLe;
    traceview::TelemetryFieldSchema seq;
    seq.fieldId = 1;
    seq.order = 0;
    seq.type = traceview::TelemetryFieldType::UInt32;
    traceview::TelemetryFieldSchema rate;
    rate.fieldId = 2;
    rate.order = 1;
    rate.type = traceview::TelemetryFieldType::UInt32;
    traceview::TelemetryFieldSchema samples;
    samples.fieldId = 3;
    samples.order = 2;
    samples.type = traceview::TelemetryFieldType::Int16;
    samples.elementCount = 0;
    samples.maxElementCount = 1024;
    schema.fields = {seq, rate, samples};
    return schema;
}

// PACKED_LE body: seq, rate, then `count` samples 0, -1, 2, -3, ...
QByteArray streamBody(quint32 seq, quint32 rate, int count) {
    QByteArray body;
    auto put = [&body](quint64 value, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            body.append(char((value >> (8 * i)) & 0xFF));
        }
    };
    put(seq, 4);
    put(rate, 4);
    put(quint64(count), 2);
    for (int i = 0; i < count; ++i) {
        const qint16 sample = qint16(i % 2 == 0 ? i : -i);
        put(quint16(sample), 2);
    }
    return body;
}

void TestTelemetryFieldRouter::arraysArriveWholeAndLongOnesAreNotFannedOut() {
    TelemetryCatalog catalog;
    catalog.registerSchema(streamSchema());
    TelemetryFieldRouter router(&catalog);

    QVector<quint16> order;  // field ids, in emission order
    int sampleElements = 0;
    QVector<float> array;
    connect(&router, &TelemetryFieldRouter::fieldSample, &router,
            [&](const TelemetryFieldBinding& binding, quint64, double) {
                if (binding.fieldId == 3) {
                    ++sampleElements;
                } else {
                    order.append(binding.fieldId);
                }
            });
    connect(&router, &TelemetryFieldRouter::arraySample, &router,
            [&](const TelemetryFieldBinding& binding, quint64 timestampUs,
                const QVector<float>& values) {
                QCOMPARE(binding.fieldId, quint16(3));
                QCOMPARE(timestampUs, quint64(777));
                order.append(binding.fieldId);
                array = values;
            });

    TelemetrySample sample;
    sample.sourceId = kSourceId;
    sample.topicId = 0x0101;
    sample.schemaVersion = 1;
    sample.timestampUs = 777;

    // Short: every element fanned out too, and the array whole after the scalars.
    sample.payload = streamBody(5, 48000, 4);
    router.onTelemetrySample(sample);
    QCOMPARE(order, (QVector<quint16>{1, 2, 3}));
    QCOMPARE(sampleElements, 4);
    QCOMPARE(array, (QVector<float>{0, -1, 2, -3}));

    // Long (a real audio block): whole only.
    order.clear();
    sampleElements = 0;
    sample.payload = streamBody(6, 83333, 1000);
    router.onTelemetrySample(sample);
    QCOMPARE(order, (QVector<quint16>{1, 2, 3}));
    QCOMPARE(sampleElements, 0);
    QCOMPARE(array.size(), 1000);
    QCOMPARE(array[999], -999.0f);
    QCOMPARE(router.diagnostics().decodeErrors, quint64(0));
}

}  // namespace

QTEST_MAIN(TestTelemetryFieldRouter)
#include "test_telemetryfieldrouter.moc"
