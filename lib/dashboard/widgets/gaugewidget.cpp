// DummyGaugeWidget: the gauge and its ring, bar and number shapes.

#include "chartwidgets.h"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>

#include "dashboard/paintframecounter.h"
#include "traceview/fontmanager.h"
#include "traceview/thememanager.h"

#include "chartwidgets_p.h"
#include "gaugepainting_p.h"

namespace traceview {

using namespace chartwidgets_detail;
using namespace gauge_detail;

namespace {

// The single most important number on a one-series gauge -- larger, bold,
// the one deliberate typography accent in the app (see "Typography" in
// docs/VISUAL_IDENTITY.md), in tabular figures under the Nice styles.
QFont gaugeValueFont(const QFont& base, const ChartStyle& style, qreal scale) {
    QFont font = chartTickFont(scaledFont(base, scale), style);
    font.setBold(true);
    return font;
}

// Ring (270 degrees) and HalfCircle (180): one arc per series, nested.
// Scientific (ChartStyle::inkGauge): the gauge as a printed protractor --
// one thin arc with its ticks, a faint band over the top 20% and a
// single-line needle per series (the first in ink, the others in their
// series color), all on the one arc.
void paintGaugeInk(QPainter& painter, const QPointF& center, double radius,
                   const GaugeScale& scale, const GaugeSweep& sweep, const GaugePaint& g) {
    painter.save();
    painter.setBrush(Qt::NoBrush);
    const QRectF arc(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
    QColor band = g.colors.frame;
    band.setAlphaF(0.22f);
    painter.setPen(QPen(band, 5.0, Qt::SolidLine, Qt::FlatCap));
    painter.drawArc(arc.adjusted(3.5, 3.5, -3.5, -3.5),
                    qtAngle(sweep.startDeg + sweep.spanDeg * 0.8), qtAngle(sweep.spanDeg * 0.2));
    painter.setPen(QPen(g.colors.frame, 1.2, Qt::SolidLine, Qt::FlatCap));
    painter.drawArc(arc, qtAngle(sweep.startDeg), qtAngle(sweep.spanDeg));
    paintGaugeTicks(painter, center, radius, 0.0, scale, /*withMinors=*/true, g.colors.frame,
                    sweep);
    for (int i = g.config.series.size() - 1; i >= 0; --i) {
        const double value = i < g.shown.size() ? g.shown[i] : qQNaN();
        if (qIsNaN(value)) {
            continue;
        }
        const QColor ink = i == 0 ? g.palette.textPrimary : g.config.series[i].color;
        painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap));
        paintGaugeRadialTick(painter, center, gaugeFraction(g.config, value), 0.0, radius - 6.0,
                             sweep);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(g.palette.textPrimary);
    painter.drawEllipse(center, 3.0, 3.0);
    painter.restore();
}

void paintGaugeDial(QPainter& painter, const QRect& area, const GaugePaint& g,
                    const GaugeSweep& sweep) {
    const int padding = chartOuterPadding();
    const int seriesCount = g.config.series.size();
    // One ring: a big centred value. Several: a legend above the arc.
    const int legendHeight =
        seriesCount > 1 ? chartLegendRowHeight(QFontMetrics(painter.font())) + padding : 0;

    QRect plotRect = area.adjusted(padding, padding, -padding, -padding);
    QRect legendRect;
    if (legendHeight > 0 && plotRect.height() - legendHeight > 0) {
        legendRect = QRect(plotRect.left(), plotRect.top(), plotRect.width(), legendHeight);
        plotRect.setTop(legendRect.bottom() + 1);
    }

    const GaugeScale scale = gaugeScale(g.config, g.style, g.view.showScaleLabels);
    const QFont baseFont = painter.font();
    const QFont tickFont = chartTickFont(baseFont, g.style);
    const double labelExtent = gaugeLabelExtent(QFontMetrics(tickFont), scale);

    const bool half = qFuzzyCompare(sweep.spanDeg, kHalfSweep.spanDeg);
    QPointF center;
    double outerRadius = 0.0;
    if (half) {
        // Flat side down: the arc needs its full width but only its radius
        // in height, so it can grow wider than a full ring would.
        const double byWidth = plotRect.width() / 2.0 - labelExtent - 4.0;
        const double byHeight = plotRect.height() - labelExtent - 8.0;
        outerRadius = qMax(kGaugeMinInnerRadius, qMin(byWidth, byHeight));
        center = QPointF(plotRect.center().x() + 0.5,
                         plotRect.top() + labelExtent + 4.0 + outerRadius);
    } else {
        const int side = qMin(plotRect.width(), plotRect.height());
        if (side <= 0) {
            return;
        }
        center = QPointF(plotRect.center().x() + 0.5, plotRect.top() + side / 2.0);
        outerRadius = qMax(kGaugeMinInnerRadius, side / 2.0 - 4.0 - labelExtent);
    }
    const double pitch = gaugeRingPitch(outerRadius, qMax(1, seriesCount));

    if (g.style.inkGauge) {
        paintGaugeInk(painter, center, outerRadius, scale, sweep, g);
        if (!scale.labels.isEmpty()) {
            painter.setFont(tickFont);
            paintGaugeScaleLabels(painter, center, outerRadius, scale, g.colors.tickLabel, sweep);
            painter.setFont(baseFont);
        }
    }

    // Innermost-first in z-order (i == 0 painted first) so an outer ring's
    // pointer/ticks never get buried under an inner one drawn on top of it.
    // A printed protractor (inkGauge, above) has no rings.
    const int rings = g.style.inkGauge ? 0 : seriesCount;
    for (int i = 0; i < rings; ++i) {
        const double ringRadius = outerRadius - i * pitch;
        if (ringRadius < kGaugeMinInnerRadius / 2.0) {
            break;  // out of room -- further rings would invert/overlap
        }
        const double penWidth = qBound(3.0, pitch - kGaugeRingGap, kGaugeMaxRingPenWidth);
        const QRectF ringRect(center.x() - ringRadius, center.y() - ringRadius, ringRadius * 2.0,
                              ringRadius * 2.0);
        const double value = i < g.shown.size() ? g.shown[i] : qQNaN();
        const bool hasValue = !qIsNaN(value);
        const double fraction = gaugeFraction(g.config, value);

        // Flat caps, not round -- a round cap left a little rounded blob
        // sticking out past the arc's true end.
        painter.setPen(QPen(g.colors.gaugeTrack, penWidth, Qt::SolidLine, Qt::FlatCap));
        painter.drawArc(ringRect, qtAngle(sweep.startDeg), qtAngle(sweep.spanDeg));

        paintGaugeTicks(painter, center, ringRadius, penWidth, scale, /*withMinors=*/i == 0,
                        g.colors.frame, sweep);
        if (i == 0 && !scale.labels.isEmpty()) {
            painter.setFont(tickFont);
            paintGaugeScaleLabels(painter, center, ringRadius + penWidth / 2.0, scale,
                                  g.colors.tickLabel, sweep);
            painter.setFont(baseFont);
        }

        if (hasValue) {
            painter.setPen(
                QPen(g.config.series[i].color, penWidth, Qt::SolidLine, Qt::FlatCap));
            painter.drawArc(ringRect, qtAngle(sweep.startDeg), qtAngle(sweep.spanDeg * fraction));
            paintGaugePointer(painter, center, ringRadius, penWidth, fraction,
                              g.palette.textPrimary, sweep);
        }
    }

    if (seriesCount == 1) {
        painter.setFont(gaugeValueFont(baseFont, g.style, 1.6));
        painter.setPen(g.palette.textPrimary);
        const QString text = gaugeValueText(g.config, g.values.value(0, qQNaN()));
        // Inside the ring for the full dial; tucked inside the arch, just
        // above the flat side, for the half circle.
        // A protractor's needle starts at the center: its full-circle
        // reading moves down, out of the needle's way.
        const QRectF textRect =
            half ? QRectF(center.x() - outerRadius,
                          center.y() - outerRadius * 0.6 - (g.style.inkGauge ? 10.0 : 0.0),
                          outerRadius * 2.0, outerRadius * 0.6)
            : g.style.inkGauge
                ? QRectF(center.x() - outerRadius, center.y() + outerRadius * 0.2,
                         outerRadius * 2.0, outerRadius * 0.5)
                : QRectF(center.x() - outerRadius, center.y() - outerRadius, outerRadius * 2.0,
                         outerRadius * 2.0);
        painter.drawText(textRect, half ? (Qt::AlignHCenter | Qt::AlignBottom) : Qt::AlignCenter,
                         text);
        painter.setFont(baseFont);
    }

    if (!legendRect.isNull()) {
        paintGaugeLegend(painter, legendRect, g.config, g.values, g.style, g.colors, g.palette);
    }
}

// Where an LED bar turns yellow and red (Segments, with zones).
constexpr double kSegmentWarnFraction = 0.65;

constexpr double kSegmentAlarmFraction = 0.85;

// A row of LED segments filling `track` up to `fraction`: green, yellow and
// red by zone when the style has zones, else all in `color`. Unlit
// segments stay faintly visible, like a real LED bar.
void paintGaugeSegments(QPainter& painter, const QRectF& track, double fraction,
                        const QColor& color, const GaugePaint& g) {
    constexpr double kGap = 2.0;
    const int count = qBound(6, int(track.width() / 9.0), 40);
    const double width = (track.width() - (count - 1) * kGap) / count;
    const int lit = qRound(qBound(0.0, fraction, 1.0) * count);
    painter.save();
    painter.setPen(Qt::NoPen);
    for (int k = 0; k < count; ++k) {
        const double at = (k + 0.5) / count;
        QColor segment = color;
        if (g.style.segmentZones) {
            segment = at >= kSegmentAlarmFraction  ? g.palette.danger
                      : at >= kSegmentWarnFraction ? g.palette.warning
                                                   : g.palette.success;
        }
        const bool on = k < lit;
        if (!on) {
            segment.setAlphaF(0.14f);
        }
        const QRectF cell(track.left() + k * (width + kGap), track.top(), width, track.height());
        if (on) {
            QColor glow = segment;
            glow.setAlphaF(0.15f);
            painter.setBrush(glow);
            painter.drawRoundedRect(cell.adjusted(-1.5, -2.0, 1.5, 2.0), 2.5, 2.5);
        }
        painter.setBrush(segment);
        painter.drawRoundedRect(cell, 1.5, 1.5);
    }
    painter.restore();
}

// One horizontal bar per series: name on the left, value on the right, a
// track with the value fill between them, and (with scale values on) a
// shared scale under the last bar.
void paintGaugeBars(QPainter& painter, const QRect& area, const GaugePaint& g,
                    bool segmented = false) {
    const int padding = chartOuterPadding();
    const int count = g.config.series.size();
    if (count == 0) {
        return;
    }
    const QRect inner = area.adjusted(padding, padding, -padding, -padding);
    const QFont baseFont = painter.font();
    const QFont tickFont = chartTickFont(baseFont, g.style);
    const QFontMetrics fm(baseFont);
    const QFontMetrics tickFm(tickFont);
    const GaugeScale scale = gaugeScale(g.config, g.style, g.view.showScaleLabels);
    const int scaleHeight = scale.labels.isEmpty() ? 0 : kGaugeTickLength + tickFm.height() + 2;

    int nameWidth = 0;
    for (const GaugeSeriesConfig& series : g.config.series) {
        nameWidth = qMax(nameWidth,
                         fm.horizontalAdvance(seriesDisplayName(series.name, series.fieldId)));
    }
    nameWidth = qMin(nameWidth, inner.width() / 3);
    int valueWidth = tickFm.horizontalAdvance(gaugeValueText(g.config, g.config.max));
    valueWidth = qMax(valueWidth, tickFm.horizontalAdvance(gaugeValueText(g.config, g.config.min)));
    valueWidth = qMax(valueWidth, tickFm.horizontalAdvance(QStringLiteral("--")));
    const int gap = kChartAxisLabelGap * 2;
    const int trackLeft = inner.left() + nameWidth + gap;
    const int trackRight = inner.right() - valueWidth - gap;
    if (trackRight - trackLeft < 10) {
        return;
    }

    const double rowHeight =
        qMin<double>((inner.height() - scaleHeight) / double(count), fm.height() * 2.6);
    const double barThickness = qBound(6.0, rowHeight * 0.45, 18.0);
    const double blockTop = inner.top() + (inner.height() - scaleHeight - rowHeight * count) / 2.0;
    const QRectF track0(trackLeft, 0, trackRight - trackLeft, barThickness);
    // The frame's corner shape on the tracks too, but scaled to a thin bar:
    // a full 8px chamfer on an 18px bar would turn its ends into arrows.
    FrameStyle trackFrame = ThemeManager::instance().currentFrameStyle();
    trackFrame.cornerSize = qMin(trackFrame.cornerSize, barThickness / 3.0);

    for (int i = 0; i < count; ++i) {
        const double rowCenter = blockTop + rowHeight * (i + 0.5);
        const QRectF track = track0.translated(0, rowCenter - barThickness / 2.0);
        const QPainterPath trackPath = frameShapePath(track, trackFrame);
        const double value = i < g.shown.size() ? g.shown[i] : qQNaN();
        if (segmented) {
            paintGaugeSegments(painter, track,
                               qIsNaN(value) ? 0.0 : gaugeFraction(g.config, value),
                               g.config.series[i].color, g);
        } else {
            painter.fillPath(trackPath, g.colors.gaugeTrack);
        }
        if (!segmented && !qIsNaN(value)) {
            const QRectF fill(track.left(), track.top(),
                              track.width() * gaugeFraction(g.config, value), track.height());
            painter.save();
            painter.setClipPath(trackPath);
            painter.fillRect(fill, g.config.series[i].color);
            painter.restore();
        }

        painter.setPen(g.colors.legendText);
        const GaugeSeriesConfig& series = g.config.series[i];
        painter.drawText(QRectF(inner.left(), rowCenter - fm.height() / 2.0, nameWidth,
                                fm.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         fm.elidedText(seriesDisplayName(series.name, series.fieldId),
                                       Qt::ElideRight, nameWidth));
        painter.setFont(tickFont);
        painter.setPen(g.palette.textPrimary);
        painter.drawText(QRectF(inner.right() - valueWidth + 1, rowCenter - tickFm.height() / 2.0,
                                valueWidth, tickFm.height()),
                         Qt::AlignRight | Qt::AlignVCenter,
                         gaugeValueText(g.config, g.values.value(i, qQNaN())));
        painter.setFont(baseFont);
    }

    if (!scale.labels.isEmpty()) {
        const double axisY = blockTop + rowHeight * count + 2.0;
        painter.setPen(QPen(g.colors.frame, 1));
        painter.setFont(tickFont);
        for (int t = 0; t < scale.majors.size(); ++t) {
            const double x = crispCoord(trackLeft + (trackRight - trackLeft) * scale.majors[t]);
            painter.drawLine(QPointF(x, axisY), QPointF(x, axisY + kGaugeTickLength));
            const int w = tickFm.horizontalAdvance(scale.labels[t]);
            painter.save();
            painter.setPen(g.colors.tickLabel);
            painter.drawText(QRectF(x - w / 2.0, axisY + kGaugeTickLength, w, tickFm.height()),
                             Qt::AlignCenter, scale.labels[t]);
            painter.restore();
        }
        painter.setFont(baseFont);
    }
}

// Just the value(s): one large number, or a row per series with its name.
void paintGaugeNumbers(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const int padding = chartOuterPadding();
    const int count = g.config.series.size();
    if (count == 0) {
        return;
    }
    const QRect inner = area.adjusted(padding, padding, -padding, -padding);
    const QFont baseFont = painter.font();
    const QFontMetrics fm(baseFont);

    if (count == 1) {
        const QString text = gaugeValueText(g.config, g.values.value(0, qQNaN()));
        // As large as fits both ways, name underneath.
        QFont font = gaugeValueFont(baseFont, g.style, 1.0);
        const int nameHeight = fm.height() + 4;
        // Measure at a reference size, then scale to whichever of width and
        // height runs out first.
        constexpr double kReference = 20.0;
        font.setPointSizeF(kReference);
        const QFontMetricsF reference(font);
        const double fit =
            qMin((inner.width() * 0.9) / qMax(1.0, reference.horizontalAdvance(text)),
                 (inner.height() - nameHeight) / qMax(1.0, reference.height()));
        font.setPointSizeF(qBound(8.0, kReference * fit, 200.0));
        painter.setFont(font);
        painter.setPen(g.config.series[0].color);
        const QRect valueRect(inner.left(), inner.top(), inner.width(),
                              inner.height() - nameHeight);
        painter.drawText(valueRect, Qt::AlignCenter, text);
        painter.setFont(baseFont);
        painter.setPen(g.colors.legendText);
        const GaugeSeriesConfig& series = g.config.series[0];
        painter.drawText(QRect(inner.left(), valueRect.bottom(), inner.width(), nameHeight),
                         Qt::AlignHCenter | Qt::AlignTop,
                         seriesDisplayName(series.name, series.fieldId));
        return;
    }

    const double rowHeight = inner.height() / double(count);
    QFont valueFont = gaugeValueFont(baseFont, g.style, 1.0);
    valueFont.setPointSizeF(qBound(8.0, rowHeight * 0.45, 28.0));
    for (int i = 0; i < count; ++i) {
        const QRectF row(inner.left(), inner.top() + rowHeight * i, inner.width(), rowHeight);
        const GaugeSeriesConfig& series = g.config.series[i];
        paintChartLegendSwatch(painter,
                               QRect(qRound(row.left()), qRound(row.top()),
                                     chartLegendSwatchWidth(g.style), qRound(row.height())),
                               series.color, ChartSeriesStyle::Solid, g.style);
        painter.setFont(baseFont);
        painter.setPen(g.colors.legendText);
        const int textLeft = qRound(row.left()) + chartLegendSwatchWidth(g.style) +
                             kChartSwatchTextGap;
        painter.drawText(QRectF(textLeft, row.top(), row.width() / 2.0, row.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         seriesDisplayName(series.name, series.fieldId));
        painter.setFont(valueFont);
        painter.setPen(g.palette.textPrimary);
        painter.drawText(row, Qt::AlignRight | Qt::AlignVCenter,
                         gaugeValueText(g.config, g.values.value(i, qQNaN())));
    }
    painter.setFont(baseFont);
}

}  // namespace

// --- DummyGaugeWidget ----------------------------------------------------

DummyGaugeWidget::DummyGaugeWidget(QWidget* parent) : StyledChartWidget(parent) {}

ChartViewFeatures DummyGaugeWidget::viewFeatures() const {
    return ChartViewFeature::GaugeShape | ChartViewFeature::ScaleLabels;
}

void DummyGaugeWidget::setConfig(const QJsonObject& config) {
    const GaugeConfig previous = m_config;
    m_config = parseGaugeConfig(config);
    // A ring that still reads the same field keeps its value, so it does not
    // flash "--" on a name or colour edit; the others start with none.
    const QVector<int> matches = matchingSeries(previous, m_config);
    QVector<double> values(matches.size(), qQNaN());
    QVector<bool> unseeded(matches.size(), true);
    for (int i = 0; i < matches.size(); ++i) {
        if (matches[i] >= 0) {
            values[i] = m_values.value(matches[i], qQNaN());
            unseeded[i] = m_unseeded.value(matches[i], true);
        }
    }
    m_values = values;
    m_unseeded = unseeded;
    m_ownColors.clear();
    for (const GaugeSeriesConfig& series : m_config.series) {
        m_ownColors.append(series.color);
    }
    refreshDataColors();
    applyViewFromConfig(config);
    update();
}

void DummyGaugeWidget::refreshDataColors() {
    for (int i = 0; i < m_config.series.size() && i < m_ownColors.size(); ++i) {
        m_config.series[i].color = ThemeManager::instance().seriesColor(i, m_ownColors[i]);
    }
}

void DummyGaugeWidget::clearChartData() {
    for (double& value : m_values) {
        value = qQNaN();
    }
    update();
}

void DummyGaugeWidget::appendFieldSample(quint16 fieldId, quint64 timestampUs, double value) {
    Q_UNUSED(timestampUs);  // a gauge only ever shows the current value
    if (m_paused) {
        return;
    }
    bool matched = false;
    for (int i = 0; i < m_config.series.size() && i < m_values.size(); ++i) {
        if (m_config.series[i].fieldId == fieldId) {
            m_values[i] = value;
            matched = true;
        }
    }
    if (matched) {
        scheduleRepaint();
    }
}

void DummyGaugeWidget::onFieldSample(const traceview::TelemetryFieldBinding& binding,
                                     quint64 timestampUs, double value) {
    if (binding.sourceId != m_config.sourceId || binding.topicId != m_config.topicId) {
        return;
    }
    appendFieldSample(binding.fieldId, timestampUs, value);
}

void DummyGaugeWidget::seedFromHistory(const FieldHistoryLookup& lookup) {
    for (int i = 0; i < m_config.series.size() && i < m_values.size(); ++i) {
        if (!m_unseeded.value(i, false)) {
            continue;
        }
        m_unseeded[i] = false;
        const TelemetrySeriesBuffer* history = lookup(m_config.series[i].fieldId);
        if (history && !history->samples().isEmpty()) {
            m_values[i] = history->samples().last().value;
        }
    }
    update();
}

void DummyGaugeWidget::paintEvent(QPaintEvent*) {
    notePaintFrame();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const ChartStyle& style = chartStyle(effectiveStyle());
    const ChartColors colors = chartColors(style, palette);

    const QRect area = paintChartCard(painter, style, colors, palette);

    const QVector<double> shown = easedValues(m_values, qAbs(m_config.max - m_config.min));
    const GaugePaint g{m_config, m_values, shown, m_view, style, colors, palette};
    switch (m_view.gaugeShape) {
        case ChartGaugeShape::HalfCircle:
            paintGaugeDial(painter, area, g, kHalfSweep);
            break;
        case ChartGaugeShape::Bar:
            paintGaugeBars(painter, area, g);
            break;
        case ChartGaugeShape::Number:
            paintGaugeNumbers(painter, area, g);
            break;
        case ChartGaugeShape::Meter:
            paintGaugeMeter(painter, area, g);
            break;
        case ChartGaugeShape::Display:
            paintGaugeDisplays(painter, area, g);
            break;
        case ChartGaugeShape::Segments:
            paintGaugeBars(painter, area, g, /*segmented=*/true);
            break;
        case ChartGaugeShape::Dial:
            paintGaugeRoundDial(painter, area, g);
            break;
        case ChartGaugeShape::Vu:
            paintGaugeVu(painter, area, g);
            break;
        case ChartGaugeShape::Edgewise:
            paintGaugeEdgewise(painter, area, g);
            break;
        case ChartGaugeShape::Counter:
            paintGaugeCounter(painter, area, g);
            break;
        case ChartGaugeShape::Arc:
            paintGaugeDial(painter, area, g, kRingSweep);
            break;
    }
}

}  // namespace traceview
