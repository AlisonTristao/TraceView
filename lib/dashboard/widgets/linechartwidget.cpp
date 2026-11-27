// DummyLineChartWidget: the line chart.

#include "chartwidgets.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>

#include "dashboard/paintframecounter.h"
#include "traceview/thememanager.h"

#include "chartwidgets_p.h"

namespace traceview {

using namespace chartwidgets_detail;

namespace {

// Line chart's Y grid in the Divisions tick placement (Dashboard style):
// just min/mid/max -- a busier grid would fight the throttled, frequently-
// redrawn plot lines for attention on a widget this small. The Nice styles
// put a gridline on every tick instead.
constexpr int kLineYGridDivisions = 2;

// Pixel step between adjacent samples, sized against the series' full
// capacity (not however many samples are buffered yet) so points always
// anchor to the right edge and scroll left as new data arrives, rather than
// rescaling every time a not-yet-full buffer grows. Matches
// chartValueToX() over timeAxisScale(), so the X ticks sit exactly under
// the samples they label.
qreal xStepFor(const QRect& plotRect, int capacity) {
    return capacity > 1 ? qreal(plotRect.width()) / qreal(capacity - 1) : 0.0;
}

// When a series packs more than two samples into each pixel column (a long
// time axis at a high rate), drawing every sample only overdraws the same
// pixels: 60k points over 400 px is 150 per column. Keeps, per column, the
// first, lowest, highest and last sample in their original order (the "M4"
// reduction) -- the polyline through them covers exactly the pixels the full
// one would, at most four points per column. Empty when not that dense.
QVector<int> denseColumnSamples(const QVector<double>& values, const QRect& plotRect,
                                qreal step) {
    QVector<int> kept;
    if (step <= 0.0 || step >= 0.5 || values.size() < 8) {
        return kept;
    }
    kept.reserve(plotRect.width() * 4 + 4);
    const int last = values.size() - 1;
    auto columnOf = [&](int i) {
        return qFloor(plotRect.right() - step * (last - i));
    };
    int i = 0;
    while (i <= last) {
        const int column = columnOf(i);
        const int first = i;
        int low = i;
        int high = i;
        // NaN never compares, so a gap sample is still kept as first/last.
        while (i <= last && columnOf(i) == column) {
            if (values[i] < values[low]) {
                low = i;
            }
            if (values[i] > values[high]) {
                high = i;
            }
            ++i;
        }
        const int end = i - 1;
        const int a = qMin(low, high);
        const int b = qMax(low, high);
        for (const int index : {first, a, b, end}) {
            if (kept.isEmpty() || kept.last() != index) {
                kept.append(index);
            }
        }
    }
    return kept;
}

// One series: per-sample glyphs for Cross/Asterisk styles, else drawn per
// `interpolation` (Linear, ZeroOrderHold steps, Stem from zero, None dots).
void paintLineSeries(QPainter& painter, const QRect& plotRect, int capacity,
                     const ChartSeriesConfig& seriesConfig, const QVector<double>& values,
                     double yMin, double yMax, ChartLineInterpolation interpolation,
                     qreal lineWidth, bool fillArea, qreal glowWidth) {
    if (values.isEmpty() || plotRect.width() <= 0 || plotRect.height() <= 0) {
        return;
    }
    const double yRange = (yMax - yMin) != 0.0 ? (yMax - yMin) : 1.0;
    const qreal step = xStepFor(plotRect, capacity);

    auto pointAt = [&](int i) -> QPointF {
        const qreal x = plotRect.right() - step * (values.size() - 1 - i);
        const qreal t = (values[i] - yMin) / yRange;
        const qreal y = plotRect.bottom() - plotRect.height() * t;
        return QPointF(x, y);
    };
    // Every drawing loop below walks sampleCount samples through sampleAt():
    // all of them, or the per-column reduction when they are denser than the
    // pixels they land on.
    const QVector<int> dense = denseColumnSamples(values, plotRect, step);
    const int sampleCount = dense.isEmpty() ? int(values.size()) : int(dense.size());
    auto sampleAt = [&](int k) { return dense.isEmpty() ? k : dense[k]; };

    if (isChartMarkerStyle(seriesConfig.style)) {
        painter.setPen(QPen(seriesConfig.color, lineWidth));
        constexpr qreal kMarkerSize = 4.0;
        for (int k = 0; k < sampleCount; ++k) {
            paintChartMarker(painter, pointAt(sampleAt(k)), seriesConfig.style, kMarkerSize);
        }
        return;
    }

    if (interpolation == ChartLineInterpolation::Stem) {
        const qreal baselineY = zeroBaselineY(plotRect, yMin, yMax);
        painter.setPen(QPen(seriesConfig.color, lineWidth, chartPenStyle(seriesConfig.style)));
        // Invariant across every sample -- set once, not per sample on this
        // hot path.
        painter.setBrush(seriesConfig.color);
        constexpr qreal kDotRadius = 2.5;
        for (int k = 0; k < sampleCount; ++k) {
            const QPointF p = pointAt(sampleAt(k));
            painter.drawLine(QPointF(p.x(), baselineY), p);
            painter.drawEllipse(p, kDotRadius, kDotRadius);
        }
        return;
    }

    if (interpolation == ChartLineInterpolation::None) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(seriesConfig.color);
        constexpr qreal kDotRadius = 2.5;
        for (int k = 0; k < sampleCount; ++k) {
            painter.drawEllipse(pointAt(sampleAt(k)), kDotRadius, kDotRadius);
        }
        return;
    }

    // A plain connect-the-dots polyline (Linear) or a polyline with an extra
    // held point ahead of each sample (ZeroOrderHold's staircase) -- a
    // reserved QPolygonF fed straight to drawPolyline() is measurably cheaper
    // than a QPainterPath for a 100+ point series repainted every frame (see
    // tools/chart_benchmark).
    QPolygonF points;
    points.reserve(interpolation == ChartLineInterpolation::ZeroOrderHold ? sampleCount * 2 - 1
                                                                          : sampleCount);
    for (int k = 0; k < sampleCount; ++k) {
        const QPointF p = pointAt(sampleAt(k));
        if (k > 0 && interpolation == ChartLineInterpolation::ZeroOrderHold) {
            points.append(QPointF(p.x(), points.last().y()));
        }
        points.append(p);
    }
    if (fillArea && points.size() > 1) {
        // Down to the plot's bottom edge, under the line itself; light
        // enough that overlapping series still read through each other.
        QPolygonF area = points;
        area.append(QPointF(points.last().x(), plotRect.bottom()));
        area.append(QPointF(points.first().x(), plotRect.bottom()));
        QColor tint = seriesConfig.color;
        tint.setAlphaF(0.2f);
        painter.setPen(Qt::NoPen);
        painter.setBrush(tint);
        painter.drawPolygon(area);
        painter.setBrush(Qt::NoBrush);
    }
    if (glowWidth > 0.0) {
        // The style's glow (Panel/Retro): a wide faint stroke under the line.
        QColor glow = seriesConfig.color;
        glow.setAlphaF(0.2f);
        painter.setPen(QPen(glow, lineWidth + glowWidth, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.drawPolyline(points);
    }
    painter.setPen(QPen(seriesConfig.color, lineWidth, chartPenStyle(seriesConfig.style)));
    painter.drawPolyline(points);
}

// A line series' value at column `x`, placed exactly as paintLineSeries()
// does. False where the line does not reach.
bool lineValueAtX(const QRect& plotRect, int capacity, const QVector<double>& values, double yMin,
                  double yMax, qreal x, qreal* outY, double* outValue) {
    if (values.size() < 2) {
        return false;
    }
    const qreal step = xStepFor(plotRect, capacity);
    if (step <= 0.0) {
        return false;
    }

    // Inverse of pointAt()'s `x = plotRect.right() - step * (size-1-i)`,
    // solved for the (possibly fractional) sample index i at column x.
    const qreal idx = (values.size() - 1) - (plotRect.right() - x) / step;
    if (idx < 0.0 || idx > values.size() - 1) {
        return false;
    }

    const int i0 = qBound(0, int(qFloor(idx)), values.size() - 1);
    const int i1 = qMin(i0 + 1, values.size() - 1);
    const qreal frac = idx - i0;
    const double value = values[i0] + (values[i1] - values[i0]) * frac;

    const double yRange = (yMax - yMin) != 0.0 ? (yMax - yMin) : 1.0;
    const qreal t = (value - yMin) / yRange;
    *outY = plotRect.bottom() - plotRect.height() * t;
    *outValue = value;
    return true;
}

// For point-only series: the sample nearest `x`, with *outX at its real
// position.
bool nearestValueAtX(const QRect& plotRect, int capacity, const QVector<double>& values,
                     double yMin, double yMax, qreal x, qreal* outX, qreal* outY,
                     double* outValue) {
    if (values.isEmpty()) {
        return false;
    }
    const qreal step = xStepFor(plotRect, capacity);
    if (step <= 0.0) {
        return false;
    }

    const qreal idx = (values.size() - 1) - (plotRect.right() - x) / step;
    if (idx < 0.0 || idx > values.size() - 1) {
        return false;
    }

    const int i = qBound(0, qRound(idx), values.size() - 1);
    const double value = values[i];
    const double yRange = (yMax - yMin) != 0.0 ? (yMax - yMin) : 1.0;
    const qreal t = (value - yMin) / yRange;
    *outX = plotRect.right() - step * (values.size() - 1 - i);
    *outY = plotRect.bottom() - plotRect.height() * t;
    *outValue = value;
    return true;
}

// ZeroOrderHold: the held value at exactly `x`.
bool heldValueAtX(const QRect& plotRect, int capacity, const QVector<double>& values, double yMin,
                  double yMax, qreal x, qreal* outY, double* outValue) {
    if (values.isEmpty()) {
        return false;
    }
    const qreal step = xStepFor(plotRect, capacity);
    if (step <= 0.0) {
        return false;
    }

    const qreal idx = (values.size() - 1) - (plotRect.right() - x) / step;
    if (idx < 0.0 || idx > values.size() - 1) {
        return false;
    }

    const int i0 = qBound(0, int(qFloor(idx)), values.size() - 1);
    const double value = values[i0];
    const double yRange = (yMax - yMin) != 0.0 ? (yMax - yMin) : 1.0;
    const qreal t = (value - yMin) / yRange;
    *outY = plotRect.bottom() - plotRect.height() * t;
    *outValue = value;
    return true;
}

// The value markers and the crosshair read, matching what was drawn: Linear
// interpolates, ZeroOrderHold holds, the rest snap to the nearest sample.
// Callers place what they draw at *outX, not `x`.
bool valueAtX(ChartLineInterpolation interpolation, bool markerStyle, const QRect& plotRect,
              int capacity, const QVector<double>& values, double yMin, double yMax, qreal x,
              qreal* outX, qreal* outY, double* outValue) {
    if (markerStyle || interpolation == ChartLineInterpolation::Stem ||
        interpolation == ChartLineInterpolation::None) {
        return nearestValueAtX(plotRect, capacity, values, yMin, yMax, x, outX, outY, outValue);
    }
    *outX = x;
    if (interpolation == ChartLineInterpolation::ZeroOrderHold) {
        return heldValueAtX(plotRect, capacity, values, yMin, yMax, x, outY, outValue);
    }
    return lineValueAtX(plotRect, capacity, values, yMin, yMax, x, outY, outValue);
}

// "Show grid point values": a dot and value pill where each series crosses
// a vertical gridline, in a fixed colour that stands out from the lines.
void paintGridPointMarkers(QPainter& painter, const QRect& plotRect, int capacity,
                           const QVector<qreal>& xLines,
                           const QVector<ChartSeriesConfig>& seriesConfigs,
                           const QVector<QVector<double>>& buffers, const QVector<double>& yMins,
                           const QVector<double>& yMaxs, ChartLineInterpolation interpolation,
                           int decimals, const QVector<bool>& hiddenSeries,
                           const ThemePalette& palette) {
    if (xLines.isEmpty()) {
        return;
    }
    constexpr qreal kDotRadius = 3.0;
    constexpr int kLabelGap = 4;
    constexpr int kLabelPadding = 3;
    const QColor markerColor = palette.textPrimary;
    const QFontMetrics fm(painter.font());
    const int textHeight = fm.height();

    for (int series = 0; series < seriesConfigs.size() && series < buffers.size(); ++series) {
        if (series < hiddenSeries.size() && hiddenSeries[series]) {
            continue;
        }
        const QVector<double>& values = buffers[series];
        const double yMin = yMins[series];
        const double yMax = yMaxs[series];
        const bool marker = isChartMarkerStyle(seriesConfigs[series].style);
        for (qreal gridX : xLines) {
            qreal x = 0.0;
            qreal y = 0.0;
            double value = 0.0;
            if (!valueAtX(interpolation, marker, plotRect, capacity, values, yMin, yMax,
                          qRound(gridX), &x, &y, &value)) {
                continue;
            }

            const QString text = QString::number(value, 'f', decimals);
            const int textWidth = fm.horizontalAdvance(text);
            // Anchored above the dot when there's room, otherwise below --
            // keeps the label inside plotRect near its top gridline instead
            // of clipping past the plot's own top edge.
            const bool above = y - kDotRadius - kLabelGap - textHeight >= plotRect.top();
            const int labelTop = above ? qRound(y - kDotRadius - kLabelGap - textHeight)
                                       : qRound(y + kDotRadius + kLabelGap);
            QRect labelRect(qRound(x) - textWidth / 2 - kLabelPadding, labelTop,
                            textWidth + kLabelPadding * 2, textHeight);
            if (labelRect.left() < plotRect.left()) {
                labelRect.moveLeft(plotRect.left());
            }
            if (labelRect.right() > plotRect.right()) {
                labelRect.moveRight(plotRect.right());
            }

            painter.setPen(Qt::NoPen);
            painter.setBrush(palette.surface);
            painter.setOpacity(0.85);
            painter.drawRoundedRect(labelRect, 2, 2);
            painter.setOpacity(1.0);

            painter.setPen(markerColor);
            painter.drawText(labelRect, Qt::AlignCenter, text);

            painter.setPen(Qt::NoPen);
            painter.setBrush(markerColor);
            painter.drawEllipse(QPointF(x, y), kDotRadius, kDotRadius);
        }
    }
}

// "Show hover crosshair": a guide line at the mouse and one balloon with
// every series' value there. Only inside plotRect.
void paintHoverCrosshair(QPainter& painter, const QRect& plotRect, int capacity,
                         const QPoint& mousePos, const QVector<ChartSeriesConfig>& seriesConfigs,
                         const QVector<QVector<double>>& buffers, const QVector<double>& yMins,
                         const QVector<double>& yMaxs, ChartLineInterpolation interpolation,
                         int decimals, const QVector<bool>& hiddenSeries,
                         const ThemePalette& palette) {
    if (!plotRect.contains(mousePos)) {
        return;
    }
    const qreal hoverX = mousePos.x();

    struct HoverRow {
        const ChartSeriesConfig* series;
        double value;
        qreal x;
        qreal y;
    };
    QVector<HoverRow> rows;
    rows.reserve(seriesConfigs.size());
    for (int i = 0; i < seriesConfigs.size() && i < buffers.size(); ++i) {
        if (i < hiddenSeries.size() && hiddenSeries[i]) {
            continue;
        }
        qreal x = 0.0;
        qreal y = 0.0;
        double value = 0.0;
        const bool found = valueAtX(interpolation, isChartMarkerStyle(seriesConfigs[i].style),
                                    plotRect, capacity, buffers[i], yMins[i], yMaxs[i], hoverX,
                                    &x, &y, &value);
        if (found) {
            rows.append({&seriesConfigs[i], value, x, y});
        }
    }
    if (rows.isEmpty()) {
        return;
    }

    painter.setPen(QPen(palette.textSecondary, 1, Qt::DashLine));
    painter.drawLine(QPointF(crispCoord(hoverX), plotRect.top()),
                     QPointF(crispCoord(hoverX), plotRect.bottom()));

    for (const HoverRow& row : rows) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(row.series->color);
        painter.drawEllipse(QPointF(row.x, row.y), 3.5, 3.5);
    }

    // Balloon sized to its widest "name: value" row, every row on the same
    // left edge instead of each hugging its own text width.
    constexpr int kSwatch = 8;
    const QFontMetrics fm(painter.font());
    const int rowHeight = qMax(kSwatch, fm.height());
    constexpr int kBalloonPadding = 6;
    constexpr int kBalloonGap = 14;  // clear of the cursor hotspot
    constexpr int kSwatchTextGap = 5;

    // Two columns: "name:" labels, then the values left-aligned on one edge,
    // each with the minus sign's room kept so a value crossing zero neither
    // shifts its digits nor resizes the balloon.
    const QFontMetricsF fmf(painter.font());
    QStringList names;
    QStringList values;
    qreal nameWidth = 0.0;
    for (const HoverRow& row : rows) {
        // The "%1: %2" label with an empty value, so each language keeps its
        // own name/colon spacing (e.g. French "nom :").
        const QString name =
            QCoreApplication::translate("ChartWidgets", "%1: %2")
                .arg(seriesDisplayName(row.series->name, row.series->fieldId), QString())
                .trimmed();
        names << name;
        values << QString::number(row.value, 'f', decimals);
        nameWidth = qMax(nameWidth, fmf.horizontalAdvance(name));
    }
    const qreal valueGap = fmf.horizontalAdvance(QLatin1Char(' '));
    const qreal valueLeft = nameWidth + valueGap;
    const int textWidth = qCeil(valueLeft + chartValueColumnWidth(fmf, values)) + 1;

    const int balloonWidth = kBalloonPadding * 2 + kSwatch + kSwatchTextGap + textWidth;
    const int balloonHeight = kBalloonPadding * 2 + rowHeight * rows.size();

    QRect balloonRect(mousePos.x() + kBalloonGap, mousePos.y() - balloonHeight / 2, balloonWidth,
                      balloonHeight);
    if (balloonRect.right() > plotRect.right()) {
        // No room to the cursor's right -- flip to its left instead.
        balloonRect.moveLeft(mousePos.x() - kBalloonGap - balloonWidth);
    }
    if (balloonRect.left() < plotRect.left()) {
        balloonRect.moveLeft(plotRect.left());
    }
    if (balloonRect.right() > plotRect.right()) {
        balloonRect.moveRight(plotRect.right());
    }
    if (balloonRect.top() < plotRect.top()) {
        balloonRect.moveTop(plotRect.top());
    }
    if (balloonRect.bottom() > plotRect.bottom()) {
        balloonRect.moveBottom(plotRect.bottom());
    }

    painter.setPen(QPen(palette.border, 1));
    painter.setBrush(palette.surface);
    painter.setOpacity(0.95);
    painter.drawRoundedRect(balloonRect, 4, 4);
    painter.setOpacity(1.0);

    for (int i = 0; i < rows.size(); ++i) {
        const int y = balloonRect.top() + kBalloonPadding + i * rowHeight;
        painter.setPen(Qt::NoPen);
        painter.setBrush(rows[i].series->color);
        painter.drawEllipse(QRect(balloonRect.left() + kBalloonPadding,
                                  y + (rowHeight - kSwatch) / 2, kSwatch, kSwatch));

        painter.setPen(palette.textPrimary);
        const int textLeft = balloonRect.left() + kBalloonPadding + kSwatch + kSwatchTextGap;
        painter.drawText(QRectF(textLeft, y, nameWidth + 1, rowHeight),
                         Qt::AlignLeft | Qt::AlignVCenter, names[i]);
        const qreal valueX = textLeft + valueLeft + chartValueSignIndent(fmf, values[i]);
        painter.drawText(QRectF(valueX, y, textLeft + textWidth - valueX, rowHeight),
                         Qt::AlignLeft | Qt::AlignVCenter, values[i]);
    }
}

}  // namespace

// --- DummyLineChartWidget ------------------------------------------------

DummyLineChartWidget::DummyLineChartWidget(QWidget* parent) : ChartWidgetBase(parent) {}

ChartViewFeatures DummyLineChartWidget::viewFeatures() const {
    return ChartViewFeature::XAxisTitle | ChartViewFeature::XTickLabels |
           ChartViewFeature::YAxisTitle | ChartViewFeature::YTickLabels |
           ChartViewFeature::YTickCount | ChartViewFeature::Legend |
           ChartViewFeature::LastValue | ChartViewFeature::GridPoints |
           ChartViewFeature::HoverCrosshair | ChartViewFeature::InfoRow |
           ChartViewFeature::InfoItems | ChartViewFeature::RangeMarkers |
           ChartViewFeature::FillArea | ChartViewFeature::LineWidth |
           ChartViewFeature::Interpolation;
}

int DummyLineChartWidget::infoRowCount() const {
    if (!m_view.showInfoRow) {
        return 0;
    }
    int windowItems = 0;
    int statistics = 0;
    for (const QString& item : m_view.infoItems) {
        (isChartInfoStatistic(item) ? statistics : windowItems) += 1;
    }
    int shownSeries = 0;
    for (int i = 0; i < m_config.series.size(); ++i) {
        shownSeries += i < m_seriesHidden.size() && m_seriesHidden[i] ? 0 : 1;
    }
    return (windowItems > 0 ? 1 : 0) + (statistics > 0 ? shownSeries : 0);
}

qreal DummyLineChartWidget::markerX(int which) const {
    return m_plotRect.right() - xStepFor(m_plotRect, m_capacity) * m_markerAgo[which];
}

int DummyLineChartWidget::markerAt(const QPoint& pos) const {
    if (!m_view.rangeMarkers || qIsNaN(m_markerAgo[0])) {
        return -1;
    }
    return chartRangeMarkerAt(m_plotRect, markerX(0), markerX(1), pos);
}

void DummyLineChartWidget::paintInfoRows(QPainter& painter, const ChartCartesianLayout& layout,
                                         const QVector<QVector<double>>& values,
                                         const ChartColors& colors) const {
    const QString right =
        m_paused ? QCoreApplication::translate("ChartWidgets", "paused") : QString();
    const bool markers = m_view.rangeMarkers && !qIsNaN(m_markerAgo[0]);
    const double agoLo = markers ? qMin(m_markerAgo[0], m_markerAgo[1]) : 0.0;
    const double agoHi = markers ? qMax(m_markerAgo[0], m_markerAgo[1]) : 0.0;
    const bool timeAxis = m_config.xAxisMode == ChartXAxisMode::Time;
    const double xUnit = timeAxis ? m_config.sampleTimeMs / 1000.0 : 1.0;
    int row = 0;

    QStringList windowItems;
    QStringList statistics;
    for (const QString& item : m_view.infoItems) {
        (isChartInfoStatistic(item) ? statistics : windowItems) << item;
    }

    // Window readouts, measured on the fullest series: its arrival rate,
    // how full the window is and the time it spans -- and the A..B span.
    if (!windowItems.isEmpty()) {
        const TelemetrySeriesBuffer* fullest = nullptr;
        for (const TelemetrySeriesBuffer& buffer : m_seriesBuffers) {
            if (fullest == nullptr || buffer.samples().size() > fullest->samples().size()) {
                fullest = &buffer;
            }
        }
        const int capacity = chartBufferCapacity(m_config);
        const int count = fullest != nullptr ? fullest->samples().size() : 0;
        double rate = 0.0;
        double span = 0.0;
        if (count >= 2) {
            span = (fullest->samples().last().timestampUs -
                    fullest->samples().first().timestampUs) /
                   1e6;
            rate = span > 0.0 ? (count - 1) / span : 0.0;
        }
        // Fixed formats and slots as wide as the widest value, so the row
        // doesn't shift as the numbers change.
        const QString capacityText = QString::number(capacity);
        QVector<ChartInfoField> fields;
        if (windowItems.contains(QLatin1String("rate"))) {
            fields.append({QCoreApplication::translate("ChartWidgets", "%1 Hz"),
                           QString::number(rate, 'f', 1), QStringLiteral("0000.0")});
        }
        if (windowItems.contains(QLatin1String("samples"))) {
            fields.append({QCoreApplication::translate("ChartWidgets", "%1 samples"),
                           QStringLiteral("%1/%2").arg(count).arg(capacity),
                           QString(capacityText.size() * 2 + 1, QLatin1Char('0'))});
        }
        if (windowItems.contains(QLatin1String("span"))) {
            fields.append({QCoreApplication::translate("ChartWidgets", "%1 s"),
                           QString::number(span, 'f', 1), QStringLiteral("0000.0")});
        }
        if (markers) {
            const double range = (agoHi - agoLo) * xUnit;
            if (timeAxis) {
                fields.append({QCoreApplication::translate("ChartWidgets", "A-B %1 s"),
                               QString::number(range, 'f', 2), QStringLiteral("0000.00")});
            } else {
                fields.append({QCoreApplication::translate("ChartWidgets", "A-B %1 samples"),
                               QString::number(qRound(range)),
                               QString(capacityText.size(), QLatin1Char('0'))});
            }
        }
        paintChartInfoRow(painter, layout, row++, fields, right, colors);
    }
    if (statistics.isEmpty()) {
        return;
    }

    // One row per shown series. Every column is as wide as the widest value
    // any Y axis allows, so the rows line up and stay put.
    const QFontMetrics fm(chartTabularFont(painter.font()));
    int leadWidth = 0;
    for (const ChartSeriesConfig& series : m_config.series) {
        leadWidth = qMax(leadWidth,
                         chartInfoLeadWidth(fm, seriesDisplayName(series.name, series.fieldId)));
    }
    double reach = 0.0;  // peak to peak can span twice the largest |value|
    for (const ChartValueAxis& axis : layout.yAxes) {
        reach = qMax(reach, 2.0 * qMax(qAbs(axis.scale.lo), qAbs(axis.scale.hi)));
    }
    const int decimals = qMax(0, m_config.decimals);
    const int integerDigits = QString::number(qint64(std::floor(reach))).size();
    QString widest = QStringLiteral("-") + QString(integerDigits, QLatin1Char('0'));
    if (decimals > 0) {
        widest += QStringLiteral(".") + QString(decimals, QLatin1Char('0'));
    }

    struct StatisticFormat {
        const char* id;
        const char* format;
    };
    static const StatisticFormat kFormats[] = {
        {"min", QT_TRANSLATE_NOOP("ChartWidgets", "min %1")},
        {"max", QT_TRANSLATE_NOOP("ChartWidgets", "max %1")},
        {"p2p", QT_TRANSLATE_NOOP("ChartWidgets", "p-p %1")},
        {"peak", QT_TRANSLATE_NOOP("ChartWidgets", "peak %1")},
        {"mean", QT_TRANSLATE_NOOP("ChartWidgets", "mean %1")},
        {"median", QT_TRANSLATE_NOOP("ChartWidgets", "median %1")},
        {"rms", QT_TRANSLATE_NOOP("ChartWidgets", "rms %1")},
    };
    for (int i = 0; i < m_config.series.size() && i < values.size(); ++i) {
        if (i < m_seriesHidden.size() && m_seriesHidden[i]) {
            continue;
        }
        const QVector<double>& series = values[i];
        const int newest = series.size() - 1;
        // Sample k sits (newest - k) samples before the newest one.
        const int first = markers ? newest - int(std::floor(agoHi)) : 0;
        const int last = markers ? newest - int(std::ceil(agoLo)) : newest;
        const SeriesStatistics stats =
            seriesStatistics(series, first, last, statistics.contains(QLatin1String("median")));
        QVector<ChartInfoField> fields;
        for (const StatisticFormat& format : kFormats) {
            const QString id = QLatin1String(format.id);
            if (!statistics.contains(id)) {
                continue;
            }
            double value = stats.rms;
            if (id == QLatin1String("min")) {
                value = stats.min;
            } else if (id == QLatin1String("max")) {
                value = stats.max;
            } else if (id == QLatin1String("p2p")) {
                value = stats.peakToPeak();
            } else if (id == QLatin1String("peak")) {
                value = stats.peak;
            } else if (id == QLatin1String("mean")) {
                value = stats.mean;
            } else if (id == QLatin1String("median")) {
                value = stats.median;
            }
            fields.append({QCoreApplication::translate("ChartWidgets", format.format),
                           stats.count > 0 ? QString::number(value, 'f', decimals)
                                           : QStringLiteral("--"),
                           widest});
        }
        const ChartSeriesConfig& config = m_config.series[i];
        paintChartInfoRow(painter, layout, row, fields, row == 0 ? right : QString(), colors,
                          {config.color, seriesDisplayName(config.name, config.fieldId),
                           leadWidth});
        ++row;
    }
}

void DummyLineChartWidget::mousePressEvent(QMouseEvent* event) {
    m_draggedMarker = event->button() == Qt::LeftButton ? markerAt(event->pos()) : -1;
    if (m_draggedMarker >= 0) {
        event->accept();
        return;
    }
    ChartWidgetBase::mousePressEvent(event);
}

void DummyLineChartWidget::mouseMoveEvent(QMouseEvent* event) {
    if (m_draggedMarker >= 0) {
        const qreal step = xStepFor(m_plotRect, m_capacity);
        if (step > 0.0) {
            m_markerAgo[m_draggedMarker] = qBound(
                0.0, (m_plotRect.right() - event->pos().x()) / step, double(m_capacity - 1));
            update();
        }
        event->accept();
        return;
    }
    if (markerAt(event->pos()) >= 0) {
        setCursor(Qt::SizeHorCursor);
    } else {
        unsetCursor();
    }
    ChartWidgetBase::mouseMoveEvent(event);
}

void DummyLineChartWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (m_draggedMarker >= 0) {
        m_draggedMarker = -1;
        event->accept();
        return;
    }
    ChartWidgetBase::mouseReleaseEvent(event);
}

void DummyLineChartWidget::paintEvent(QPaintEvent*) {
    notePaintFrame();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const ChartStyle& style = chartStyle(effectiveStyle());
    const ChartColors colors = chartColors(style, palette);

    const QRect area = paintChartCard(painter, style, colors, palette);

    const QVector<QVector<double>> values = seriesValues();
    const SeriesAxes axes = seriesAxes(values);
    CartesianChrome chrome = cartesianChrome(m_view, m_config, kLineYGridDivisions);
    chrome.infoRows = infoRowCount();
    const bool xLabeled = chrome.xTickLabels;
    const ChartConfig& config = m_config;
    const ChartCartesianLayout layout = layoutCartesianChart(
        painter, area, axes.requests, chrome, style,
        [&config, &style, xLabeled](int plotWidth, int maxTicks) {
            return timeAxisScale(config, style, xLabeled, plotWidth, maxTicks);
        });
    const QRect& plotRect = layout.plotRect;
    const int capacity = chartBufferCapacity(m_config);
    m_plotRect = plotRect;
    m_capacity = capacity;
    if (m_view.rangeMarkers) {
        // First shown: A at a quarter of the window, B at three quarters.
        if (qIsNaN(m_markerAgo[0])) {
            m_markerAgo[0] = 0.75 * (capacity - 1);
            m_markerAgo[1] = 0.25 * (capacity - 1);
        }
        for (double& ago : m_markerAgo) {
            ago = qBound(0.0, ago, double(qMax(0, capacity - 1)));
        }
    }

    paintCartesianAxes(painter, layout, chrome, style, colors,
                       chartTimeAxisTitle(m_config.xAxisMode));

    QVector<double> yMins(m_config.series.size());
    QVector<double> yMaxs(m_config.series.size());
    for (int i = 0; i < m_config.series.size(); ++i) {
        const ValueScale& scale = layout.yAxes[axes.axisOfSeries[i]].scale;
        yMins[i] = scale.lo;
        yMaxs[i] = scale.hi;
    }

    // Clipped to the plot: a Fixed range narrower than the data, or a line
    // wider than 1px at the edge, must not spill over the axis labels.
    painter.save();
    painter.setClipRect(plotRect.adjusted(-1, -1, 1, 1));
    for (int i = 0; i < m_config.series.size() && i < values.size(); ++i) {
        // A series hidden via its legend entry is dropped from the plot
        // entirely, not just faded -- only the legend itself keeps showing
        // it, grayed, so the same click can restore it.
        if (i < m_seriesHidden.size() && m_seriesHidden[i]) {
            continue;
        }
        paintLineSeries(painter, plotRect, capacity, m_config.series[i], values[i], yMins[i],
                        yMaxs[i], m_view.interpolation, effectiveLineWidth(m_view, style),
                        m_view.fillArea, style.glowWidth);
    }
    painter.restore();

    if (m_view.rangeMarkers) {
        paintChartRangeMarkers(painter, m_plotRect, markerX(0), markerX(1), palette);
    }

    // Gated on showGrid too -- the markers are dots at the gridline
    // crossings, so they lose their reference entirely once the gridlines
    // themselves are hidden.
    if (m_view.showGridPointMarkers && m_config.showGrid) {
        paintGridPointMarkers(painter, plotRect, capacity, chartXGridPixels(layout),
                              m_config.series, values, yMins, yMaxs, m_view.interpolation,
                              m_config.decimals, m_seriesHidden, palette);
    }
    // Before the crosshair: an in-plot legend sits over the lines, and the
    // hover balloon over everything.
    paintLegends(painter, layout, values, m_view.showLastValueRow, style, colors, palette);
    if (chrome.infoRows > 0) {
        paintInfoRows(painter, layout, values, colors);
    }

    if (m_view.showHoverCrosshair && m_hasHoverPos) {
        paintHoverCrosshair(painter, plotRect, capacity, m_hoverPos, m_config.series, values,
                            yMins, yMaxs, m_view.interpolation, m_config.decimals,
                            m_seriesHidden, palette);
    }
}

}  // namespace traceview
