#pragma once

// Gauge geometry shared by gaugewidget.cpp and gaugeinstruments.cpp only.

#include "chartwidgets.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QPainter>
#include <cmath>

#include "chartwidgets_p.h"

namespace traceview {
namespace gauge_detail {

using namespace chartwidgets_detail;

// --- Gauge geometry ---------------------------------------------------
//
// The Ring and HalfCircle gauge shapes draw one arc per configured series,
// all sharing one sweep at successively smaller radii -- ring 0 outermost,
// each following ring nested inside it. See DummyGaugeWidget::paintEvent().

// Where a gauge's arc starts and how far it sweeps, in plain degrees (0 = 3
// o'clock, counter-clockwise positive, so a negative span runs clockwise).
// Qt's drawArc() wants 1/16th degrees -- see qtAngle().
struct GaugeSweep {
    double startDeg;
    double spanDeg;
};

// 12 o'clock clockwise to 9 o'clock, a 90 degree gap at the bottom.
constexpr GaugeSweep kRingSweep{90.0, -270.0};

// 9 o'clock over the top to 3 o'clock -- a speedometer, flat side down.
constexpr GaugeSweep kHalfSweep{180.0, -180.0};

inline int qtAngle(double degrees) {
    return qRound(degrees * 16.0);
}

// Ring stroke up to 8px with kGaugeRingGap between rings; gaugeRingPitch()
// shrinks the pitch only when the rings would pass kGaugeMinInnerRadius.
constexpr double kGaugeMaxRingPenWidth = 8.0;

constexpr double kGaugeRingGap = 3.0;

constexpr double kGaugeDefaultRingPitch = 16.0;

constexpr double kGaugeMinRingPitch = 6.0;

constexpr double kGaugeMinInnerRadius = 18.0;

// Center-to-center spacing between successive rings. A single ring ignores
// this for radius (there's nothing to space it from) but still uses it to
// derive its own pen width -- see paintGaugeDial().
inline double gaugeRingPitch(double outerRadius, int ringCount) {
    if (ringCount <= 1) {
        return kGaugeDefaultRingPitch;
    }
    const double available = qMax(0.0, outerRadius - kGaugeMinInnerRadius);
    return qBound(kGaugeMinRingPitch, available / (ringCount - 1), kGaugeDefaultRingPitch);
}

// A point at `fraction` along `sweep` (0 = its start, 1 = its end),
// `radius` out from `center`. Shared by the ruler ticks, the scale labels
// and the value pointer below.
inline QPointF pointOnGaugeArc(const QPointF& center, double radius, double fraction,
                        const GaugeSweep& sweep) {
    const double angleRad = qDegreesToRadians(sweep.startDeg + sweep.spanDeg * fraction);
    return QPointF(center.x() + radius * qCos(angleRad), center.y() - radius * qSin(angleRad));
}

inline void paintGaugeRadialTick(QPainter& painter, const QPointF& center, double fraction,
                          double innerRadius, double outerRadius, const GaugeSweep& sweep) {
    painter.drawLine(pointOnGaugeArc(center, innerRadius, fraction, sweep),
                     pointOnGaugeArc(center, outerRadius, fraction, sweep));
}

// Divisions-mode ruler: one graduation mark every 10% of the configured
// range -- a curved ruler around the arc so the eye has a scale to read the
// fill against, not just the bare filled/unfilled split.
constexpr int kGaugeTickDivisions = 10;

constexpr double kGaugeTickLength = 4.0;

constexpr double kGaugeMinorTickLength = 2.0;

constexpr double kGaugeLabelGap = 3.0;

// Scale labels on a 270 degree arc need more room each than on a straight
// axis, so a gauge gets fewer ticks than its diameter alone would allow.
constexpr int kGaugeMaxNiceTicks = 7;

// The gauge's scale as sweep fractions (0..1): the major tick positions,
// the minor ones between them (Nice placement only), and the labels for the
// major ones. Divisions placement without labels keeps the original ten
// equal steps.
struct GaugeScale {
    QVector<double> majors;
    QVector<double> minors;
    QStringList labels;  // same order as majors, empty when unlabeled
};

inline GaugeScale gaugeScale(const GaugeConfig& config, const ChartStyle& style, bool labeled) {
    GaugeScale scale;
    const double range = config.max - config.min;
    if ((style.ticks == ChartTickPlacement::Divisions && !labeled) || range == 0.0) {
        for (int i = 0; i <= kGaugeTickDivisions; ++i) {
            scale.majors.append(double(i) / kGaugeTickDivisions);
        }
        return scale;
    }
    const NiceScale nice = niceScale(config.min, config.max, kGaugeMaxNiceTicks, false);
    for (double tick : nice.ticks) {
        scale.majors.append((tick - config.min) / range);
        if (labeled) {
            scale.labels.append(formatTick(tick, nice.decimals));
        }
    }
    // Five minor steps per major step, skipped when they would crowd.
    const double minorStep = nice.step / 5.0;
    if (range / minorStep <= 60.0) {
        const double first = std::ceil(qMin(config.min, config.max) / minorStep) * minorStep;
        for (double v = first; v <= qMax(config.min, config.max) + minorStep * 1e-9;
             v += minorStep) {
            scale.minors.append((v - config.min) / range);
        }
    }
    return scale;
}

// Minor ticks only on the outermost ring (`withMinors`) -- repeated on
// every nested ring they turn into noise, and the rings share one scale.
inline void paintGaugeTicks(QPainter& painter, const QPointF& center, double ringRadius, double penWidth,
                     const GaugeScale& scale, bool withMinors, const QColor& color,
                     const GaugeSweep& sweep) {
    painter.setPen(QPen(color, 1));
    const double outer = ringRadius + penWidth / 2.0;
    if (withMinors) {
        for (double fraction : scale.minors) {
            paintGaugeRadialTick(painter, center, fraction, outer, outer + kGaugeMinorTickLength,
                                 sweep);
        }
    }
    for (double fraction : scale.majors) {
        paintGaugeRadialTick(painter, center, fraction, outer, outer + kGaugeTickLength, sweep);
    }
}

// Room the scale labels need outside the outermost ring's ticks.
inline double gaugeLabelExtent(const QFontMetrics& fm, const GaugeScale& scale) {
    if (scale.labels.isEmpty()) {
        return 0.0;
    }
    int widest = 0;
    for (const QString& label : scale.labels) {
        widest = qMax(widest, fm.horizontalAdvance(label));
    }
    return kGaugeTickLength + kGaugeLabelGap + qMax(widest, fm.height());
}

// Each label centered just past its tick: pushed out by half of its own
// extent along the radial direction, so wide labels at 3/9 o'clock and tall
// ones at 12/6 o'clock clear the tick equally.
inline void paintGaugeScaleLabels(QPainter& painter, const QPointF& center, double edgeRadius,
                           const GaugeScale& scale, const QColor& color, const GaugeSweep& sweep) {
    const QFontMetrics fm(painter.font());
    painter.setPen(color);
    for (int i = 0; i < scale.majors.size() && i < scale.labels.size(); ++i) {
        const double fraction = scale.majors[i];
        const double angle = qDegreesToRadians(sweep.startDeg + sweep.spanDeg * fraction);
        const int width = fm.horizontalAdvance(scale.labels[i]);
        const double radialHalf =
            qAbs(qCos(angle)) * width / 2.0 + qAbs(qSin(angle)) * fm.height() / 2.0;
        const QPointF at = pointOnGaugeArc(
            center, edgeRadius + kGaugeTickLength + kGaugeLabelGap + radialHalf, fraction, sweep);
        const QRectF rect(at.x() - width / 2.0, at.y() - fm.height() / 2.0, width, fm.height());
        painter.drawText(rect, Qt::AlignCenter, scale.labels[i]);
    }
}

// How far the pointer pokes past each edge of its ring -- long enough to
// read as a needle tip crossing the track, not just another (slightly
// thicker) tick.
constexpr double kGaugePointerOvershoot = 4.0;

// The exact-value marker: a short, bright line crossing the ring right at
// the current value's angle -- distinct from the filled value arc (which
// shows magnitude via its sweep length, hard to judge precisely by eye) and
// from the ruler ticks above (which mark the scale, not the reading).
inline void paintGaugePointer(QPainter& painter, const QPointF& center, double ringRadius, double penWidth,
                       double fraction, const QColor& color, const GaugeSweep& sweep) {
    painter.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap));
    const double inner = ringRadius - penWidth / 2.0 - kGaugePointerOvershoot;
    const double outer = ringRadius + penWidth / 2.0 + kGaugePointerOvershoot;
    paintGaugeRadialTick(painter, center, fraction, inner, outer, sweep);
}

// A gauge value as text: "--" before the first sample, else the value with
// the gauge's decimals and unit.
inline QString gaugeValueText(const GaugeConfig& config, double value) {
    return qIsNaN(value) ? QStringLiteral("--")
                         : QStringLiteral("%1%2").arg(value, 0, 'f', config.decimals)
                               .arg(config.unit);
}

inline double gaugeFraction(const GaugeConfig& config, double value) {
    const double range = config.max - config.min;
    return !qIsNaN(value) && range != 0.0 ? qBound(0.0, (value - config.min) / range, 1.0) : 0.0;
}

// The name + current value of every ring, side by side in one row above the
// arc -- same legend building blocks as the line/bar charts -- takes over the
// "what number is this" job the single big centered label handles for a
// one-ring gauge, since there's no room left in the center for more than one
// such label once rings start nesting.
inline void paintGaugeLegend(QPainter& painter, const QRect& area, const GaugeConfig& config,
                      const QVector<double>& values, const ChartStyle& style,
                      const ChartColors& colors, const ThemePalette& palette) {
    const QFontMetrics fm(painter.font());
    const int rowHeight = chartLegendRowHeight(fm);

    QStringList texts;
    QVector<ChartLegendEntry> entries;
    for (int i = 0; i < config.series.size(); ++i) {
        const double value = i < values.size() ? values[i] : qQNaN();
        const QString valueText = qIsNaN(value)
                                      ? QCoreApplication::translate("ChartWidgets", "--")
                                      : QCoreApplication::translate("ChartWidgets", "%1%2")
                                            .arg(value, 0, 'f', config.decimals)
                                            .arg(config.unit);
        // "%1  %2" fixes name-before-value order -- a translator wanting to
        // swap that order for a given language would need to reorder these
        // placeholders; not attempted for this pass.
        texts << QCoreApplication::translate("ChartWidgets", "%1  %2")
                     .arg(seriesDisplayName(config.series[i].name, config.series[i].fieldId),
                          valueText);
        entries.append({config.series[i].color, ChartSeriesStyle::Solid, false});
    }

    const QVector<ChartLegendColumn> columns = chartLegendColumns(
        fm, area.left(), area.right(), config.series.size(), {texts}, style);
    paintChartLegendRow(painter, area.top(), rowHeight, columns, entries, texts, style, colors,
                        palette);
}

// Everything a gauge shape needs to draw one frame.
struct GaugePaint {
    const GaugeConfig& config;
    const QVector<double>& values;  // latest readings, for text
    const QVector<double>& shown;   // eased readings, for fills/needles
    const ChartViewOptions& view;
    const ChartStyle& style;
    const ChartColors& colors;
    const ThemePalette& palette;
};

// Analog instrument faces, in gaugeinstruments.cpp.
void paintGaugeMeter(QPainter& painter, const QRect& area, const GaugePaint& g);
void paintGaugeRoundDial(QPainter& painter, const QRect& area, const GaugePaint& g);
void paintGaugeVu(QPainter& painter, const QRect& area, const GaugePaint& g);
void paintGaugeEdgewise(QPainter& painter, const QRect& area, const GaugePaint& g);
void paintGaugeCounter(QPainter& painter, const QRect& area, const GaugePaint& g);
void paintGaugeDisplays(QPainter& painter, const QRect& area, const GaugePaint& g);

}  // namespace gauge_detail
}  // namespace traceview
