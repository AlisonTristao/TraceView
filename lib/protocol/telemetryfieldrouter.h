#pragma once

#include <QObject>
#include <QVector>
#include <QtGlobal>

#include "protocol/telemetrycatalog.h"
#include "protocol/telemetrysample.h"
#include "telemetry/telemetrybinding.h"

namespace traceview {

// Decodes each TelemetrySample against its TelemetryCatalog schema and emits
// one fieldSample() per (field, element): a plain in-process fan-out, any
// number of consumers may connect. The origin's timestamp_us is passed through
// untouched, never replaced by arrival time.
class TelemetryFieldRouter : public QObject {
    Q_OBJECT

public:
    // An array field longer than this is not fanned out into per-element
    // fieldSample()s: a stream block (audio: ~1000 samples, ~80 blocks/s)
    // would otherwise flood every chart, the telemetry history and the
    // device scripts with tens of thousands of signals per second. Such a
    // field only arrives whole, through arraySample().
    static constexpr int kMaxFannedArrayElements = 64;

    struct Diagnostics {
        quint64 samplesDecoded = 0;
        quint64 schemaUnknown = 0;  // no (source, topic, schema_version) match
        quint64 decodeErrors = 0;   // schema known, payload invalid or an
                                    // encoding this router can't decode
    };

    explicit TelemetryFieldRouter(TelemetryCatalog* catalog, QObject* parent = nullptr);

    const Diagnostics& diagnostics() const {
        return m_diagnostics;
    }

public slots:
    void onTelemetrySample(const traceview::TelemetrySample& sample);

signals:
    void fieldSample(const traceview::TelemetryFieldBinding& binding, quint64 timestampUs,
                     double value);
    // Every array field of a PACKED_LE/TLV_LE sample, whole, in engineering
    // units -- after the fieldSample()s of the fields that precede it in the
    // same sample, so a consumer can pair it with those scalars (a stream's
    // seq and rate). `binding.elementIndex` is 0.
    void arraySample(const traceview::TelemetryFieldBinding& binding, quint64 timestampUs,
                     const QVector<float>& values);
    // After the last fieldSample()/arraySample() of one PACKED_LE/TLV_LE
    // sample: lets a consumer that wants the sample whole (the script bridge)
    // emit it now instead of waiting for the next one.
    void sampleDecoded(quint32 sourceId, quint16 topicId, quint64 timestampUs);
    // Whole-body UTF8 telemetry (telemetry.md section 12.2). Text topics do
    // not have field identities: the stable binding is (source, topic), and
    // the body after schema_version is the complete replacement document.
    void textSample(quint32 sourceId, quint16 topicId, quint64 timestampUs,
                    const QString& text);
    // Whole-body OPAQUE_BYTES telemetry -- same (source, topic) identity as
    // textSample(), but this layer does not know the byte layout (e.g. a
    // packed bitmap): raw bytes only, a consumer that knows the specific
    // document format decodes them (see TextBoardWidget::onBinarySample()).
    // `fragmentCount` is TelemetrySample::fragmentCount passed through
    // unchanged -- how many wire fragments this sample was reassembled from.
    // Forward the declared schema version; consumers must not infer it from length.
    void binarySample(quint32 sourceId, quint16 topicId, quint64 timestampUs,
                      quint8 fragmentCount, const QByteArray& body, quint16 schemaVersion = 1);
    // No catalog entry for (sourceId, topicId, schemaVersion): the sample is
    // dropped, and ManifestClient re-requests the manifest (rate-limited).
    void unknownSchema(quint32 sourceId, quint16 topicId, quint16 schemaVersion);

private:
    TelemetryCatalog* m_catalog;
    Diagnostics m_diagnostics;
};

}  // namespace traceview
