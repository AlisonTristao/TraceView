// DummyBarChartWidget: the bar chart.

#include "chartwidgets.h"

#include <QCoreApplication>
#include <QPainter>

#include "dashboard/paintframecounter.h"
#include "traceview/thememanager.h"

#include "chartwidgets_p.h"

namespace traceview {

using namespace chartwidgets_detail;

namespace {

// Bar chart's Y grid in the Divisions tick placement: one line every 10% of
// the configured range (11 lines, 10 bands) -- unlike the line chart,
// snapshot bars have nothing else competing for attention in the plot area,
// and reading a bar's height off a fine-grained ruler is the whole point of
// the fixed 0-100%-style range these are normally configured with.
constexpr int kBarYGridDivisions = 10;

// Bar slot geometry shared by paintBarSnapshot() and the category ticks
// under each bar: one slot per *visible* series, so hiding one (legend
// click) re-centers the rest instead of leaving a gap.
struct BarSlots {
    QVector<int> visible;  // series index per slot
    qreal slotWidth = 0.0;
};

BarSlots barSlots(const QRect& plotRect, int seriesCount, const QVector<bool>& hiddenSeries) {
    BarSlots bars;
    for (int i = 0; i < seriesCount; ++i) {
        if (i >= hiddenSeries.size() || !hiddenSeries[i]) {
            bars.visible.append(i);
        }
    }
    if (!bars.visible.isEmpty()) {
        bars.slotWidth = qreal(plotRect.width()) / qreal(bars.visible.size());
    }
    return bars;
}

// One fixed-position bar per visible series, each redrawn from that
// series' latest buffered value alone, with that value printed in the
// bottom legend band under its bar when `showValues`.
void paintBarSnapshot(QPainter& painter, const ChartCartesianLayout& layout, const BarSlots& bars,
                      const QVector<ChartSeriesConfig>& seriesConfigs,
                      const QVector<QVector<double>>& buffers, const QVector<double>& shown,
                      const QVector<double>& yMins, const QVector<double>& yMaxs, int decimals,
                      bool showValues, const ChartStyle& style, const ChartColors& colors) {
    const QRect& plotRect = layout.plotRect;
    if (bars.visible.isEmpty() || plotRect.width() <= 0 || plotRect.height() <= 0) {
        return;
    }
    const qreal barWidth = qMax(1.0, bars.slotWidth * style.barWidthFraction);

    for (int slotIndex = 0; slotIndex < bars.visible.size(); ++slotIndex) {
        const int series = bars.visible[slotIndex];
        const double yMin = yMins[series];
        const double yMax = yMaxs[series];
        const double yRange = (yMax - yMin) != 0.0 ? (yMax - yMin) : 1.0;
        const qreal zeroY = zeroBaselineY(plotRect, yMin, yMax);
        const qreal slotLeft = plotRect.left() + bars.slotWidth * slotIndex;
        const qreal x = slotLeft + (bars.slotWidth - barWidth) / 2.0;

        const QVector<double>& values =
            series < buffers.size() ? buffers[series] : QVector<double>();
        const bool hasValue = !values.isEmpty();
        if (hasValue) {
            // The bar height eases (StyledChartWidget::easedValues()); the
            // printed value below is always the real reading.
            const double value = !qIsNaN(shown.value(series, qQNaN())) ? shown[series]
                                                                       : values.last();
            const qreal t = qBound(0.0, (value - yMin) / yRange, 1.0);
            const qreal barTop = plotRect.bottom() - plotRect.height() * t;
            const QColor color = seriesConfigs[series].color;
            if (style.barOutline) {
                painter.setPen(QPen(color.darker(140), 1));
            } else {
                painter.setPen(Qt::NoPen);
            }
            painter.setBrush(color);
            if (style.barHatch) {
                // Scientific: hatched in the series color, the hatch
                // changing from one series to the next, as in print.
                static const Qt::BrushStyle kHatches[] = {
                    Qt::BDiagPattern, Qt::FDiagPattern, Qt::DiagCrossPattern, Qt::CrossPattern};
                painter.setPen(QPen(color, 1.0));
                painter.setBrush(QBrush(color, kHatches[series % 4]));
            }
            const QRectF bar(x, qMin(barTop, zeroY), barWidth, qAbs(barTop - zeroY));
            if (style.barCells) {
                // Retro: the bar as a stack of cells from the baseline, the
                // last one cut to the value so the height stays exact.
                constexpr qreal kCellHeight = 8.0;
                constexpr qreal kCellGap = 2.0;
                painter.setPen(Qt::NoPen);
                const bool up = barTop <= zeroY;
                for (qreal done = 0.0; done < bar.height(); done += kCellHeight + kCellGap) {
                    const qreal h = qMin(kCellHeight, bar.height() - done);
                    const qreal top = up ? zeroY - done - h : zeroY + done;
                    painter.drawRect(QRectF(x, top, barWidth, h));
                }
            } else {
                painter.drawRect(bar);
            }
        }

        if (showValues) {
            painter.setPen(colors.tickLabel);
            const QString text = hasValue ? QString::number(values.last(), 'f', decimals)
                                          : QCoreApplication::translate("ChartWidgets", "--");
            const QRect labelRect(qRound(slotLeft), layout.bottomLegendTop,
                                  qRound(bars.slotWidth), layout.legendRowHeight);
            painter.drawText(labelRect, Qt::AlignCenter, text);
        }
    }
}

}  // namespace

// --- DummyBarChartWidget -------------------------------------------------

DummyBarChartWidget::DummyBarChartWidget(QWidget* parent) : ChartWidgetBase(parent) {}

ChartViewFeatures DummyBarChartWidget::viewFeatures() const {
    return ChartViewFeature::YAxisTitle | ChartViewFeature::YTickLabels |
           ChartViewFeature::YTickCount | ChartViewFeature::Legend |
           ChartViewFeature::LastValue;
}

void DummyBarChartWidget::paintEvent(QPaintEvent*) {
    notePaintFrame();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const ChartStyle& style = chartStyle(effectiveStyle());
    const ChartColors colors = chartColors(style, palette);

    const QRect area = paintChartCard(painter, style, colors, palette);

    const QVector<QVector<double>> values = seriesValues();
    const SeriesAxes axes = seriesAxes(values);
    // No time/sample X axis -- a fixed bar per series, each labeled with its
    // own current value directly below it rather than scrolling through
    // history.
    CartesianChrome chrome = cartesianChrome(m_view, m_config, kBarYGridDivisions);
    // The bottom row carries each bar's value label, not a legend row.
    chrome.bottomLegendRow = m_view.showLastValueRow;
    const ChartCartesianLayout layout =
        layoutCartesianChart(painter, area, axes.requests, chrome, style);

    const BarSlots bars = barSlots(layout.plotRect, m_config.series.size(), m_seriesHidden);
    QVector<qreal> barCenters;
    for (int i = 0; i < bars.visible.size(); ++i) {
        barCenters.append(layout.plotRect.left() + bars.slotWidth * (i + 0.5));
    }
    paintCartesianAxes(painter, layout, chrome, style, colors, QString(), barCenters);

    QVector<double> yMins(m_config.series.size());
    QVector<double> yMaxs(m_config.series.size());
    for (int i = 0; i < m_config.series.size(); ++i) {
        const ValueScale& scale = layout.yAxes[axes.axisOfSeries[i]].scale;
        yMins[i] = scale.lo;
        yMaxs[i] = scale.hi;
    }
    QVector<double> latest;
    double span = 0.0;
    for (int i = 0; i < m_config.series.size(); ++i) {
        latest.append(i < values.size() && !values[i].isEmpty() ? values[i].last() : qQNaN());
        span = qMax(span, yMaxs[i] - yMins[i]);
    }
    const QVector<double> shown = easedValues(latest, span);
    paintBarSnapshot(painter, layout, bars, m_config.series, values, shown, yMins, yMaxs,
                     m_config.decimals, m_view.showLastValueRow, style, colors);

    // Names only -- each bar already carries its own current value (see
    // above).
    paintLegends(painter, layout, values, /*withValues=*/false, style, colors, palette);
}

}  // namespace traceview
