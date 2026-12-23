// StyledChartWidget and ChartWidgetBase, the bases of every chart widget.

#include "chartwidgets.h"

#include <QCoreApplication>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <cmath>

#include "dashboard/repaintclock.h"
#include "dashboard/widgets/controlpainting.h"
#include "preferences/appsettings.h"
#include "traceview/fontmanager.h"
#include "traceview/thememanager.h"

#include "chartwidgets_p.h"

namespace traceview {

using namespace chartwidgets_detail;

namespace {

// A series buffer's latest sample, formatted with the chart's own decimals.
// "--" for a series with no data yet rather than 0 -- an absent reading and
// an actual zero reading need to look different.
QString formatLatestValue(const QVector<double>& buffer, int decimals) {
    if (buffer.isEmpty()) {
        return QCoreApplication::translate("ChartWidgets", "--");
    }
    return QString::number(buffer.last(), 'f', decimals);
}

}  // namespace

// --- StyledChartWidget ---------------------------------------------------

StyledChartWidget::StyledChartWidget(QWidget* parent) : DashboardWidget(parent) {
    connect(&AppSettings::instance(), &AppSettings::chartStyleChanged, this, [this] {
        if (m_view.followAppStyle) {
            update();
        }
    });
    // Every appearance change (data colors included) arrives as
    // themeChanged; the repaint itself comes from the stylesheet re-apply.
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const ThemePalette&) {
                refreshDataColors();
                update();
            });
}

bool StyledChartWidget::printedOnCanvas() const {
    return printable() && chartStyle(effectiveStyle()).printed;
}

void StyledChartWidget::setFigure(int number, const QString& title) {
    syncPrintedBackground();
    if (number == m_figureNumber && title == m_figureTitle) {
        return;
    }
    m_figureNumber = number;
    m_figureTitle = title;
    update();
}

void StyledChartWidget::setEditModeHint(bool editMode) {
    m_editMode = editMode;
    syncPrintedBackground();
    update();
}

void StyledChartWidget::syncPrintedBackground() {
    setAttribute(Qt::WA_StyledBackground, !(bareCard() || (printedOnCanvas() && !m_editMode)));
}

void StyledChartWidget::bareCardChanged() {
    syncPrintedBackground();
    update();
}

QRect StyledChartWidget::paintChartCard(QPainter& painter, const ChartStyle& style,
                                        const ChartColors& colors, const ThemePalette& palette) {
    const bool printed = printedOnCanvas();
    if (!printed || m_editMode) {
        paintChartBackground(painter, *this, palette);
    }
    paintChartScrews(painter, *this, style);
    if (!printed || (m_figureNumber <= 0 && m_figureTitle.isEmpty())) {
        return rect();
    }

    // The caption, as under a figure in a paper: "Fig. 2 -- Motor current."
    painter.save();
    const QFont plain = serifFont(painter.font());
    QFont bold = plain;
    bold.setBold(true);
    const QFontMetrics plainMetrics(plain);
    const QFontMetrics boldMetrics(bold);
    const int padding = chartOuterPadding();
    const int height = plainMetrics.height();
    const QRect caption(padding, rect().bottom() - padding / 2 - height, width() - 2 * padding,
                        height);
    QString label;
    if (m_figureNumber > 0) {
        label = QCoreApplication::translate("ChartWidgets", "Fig. %1").arg(m_figureNumber);
    }
    QString text = m_figureTitle.trimmed();
    if (!text.isEmpty()) {
        if (!text.endsWith(QLatin1Char('.')) && !text.endsWith(QLatin1Char('?')) &&
            !text.endsWith(QLatin1Char('!'))) {
            text += QLatin1Char('.');
        }
        if (!label.isEmpty()) {
            text = QStringLiteral(" \u2014 ") + text;
        }
    }
    int x = caption.left();
    painter.setPen(palette.textPrimary);
    if (!label.isEmpty()) {
        painter.setFont(bold);
        painter.drawText(QRect(x, caption.top(), caption.width(), height),
                         Qt::AlignLeft | Qt::AlignVCenter, label);
        x += boldMetrics.horizontalAdvance(label);
    }
    painter.setFont(plain);
    painter.setPen(colors.legendText);
    const int room = caption.right() - x;
    painter.drawText(QRect(x, caption.top(), qMax(0, room), height),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     plainMetrics.elidedText(text, Qt::ElideRight, qMax(0, room)));
    painter.restore();
    return rect().adjusted(0, 0, 0, -(height + padding / 2 + 2));
}

// Easing time constant: ~95% of the way in 3 tau (about 120ms).
constexpr double kEaseTauMs = 40.0;

QVector<double> StyledChartWidget::easedValues(const QVector<double>& targets, double range) {
    if (ThemeManager::instance().reduceMotion() || m_eased.size() != targets.size()) {
        m_eased = targets;
        m_easeClock.restart();
        return m_eased;
    }
    const double dt = qMin<double>(100.0, m_easeClock.isValid() ? m_easeClock.restart() : 16.0);
    const double step = 1.0 - std::exp(-dt / kEaseTauMs);
    const double settle = qMax(1e-9, qAbs(range) * 0.002);
    bool settled = true;
    for (int i = 0; i < targets.size(); ++i) {
        const double target = targets[i];
        double& shown = m_eased[i];
        if (!std::isfinite(target) || !std::isfinite(shown)) {
            shown = target;
            continue;
        }
        shown += (target - shown) * step;
        if (qAbs(target - shown) <= settle) {
            shown = target;
        } else {
            settled = false;
        }
    }
    if (!settled) {
        // Same pending flag and interval as data repaints: the next eased
        // frame rides along with the render profile's frame instead of
        // running its own 60 Hz loop next to it.
        scheduleRepaint();
    }
    return m_eased;
}

ChartStyleId StyledChartWidget::effectiveStyle() const {
    return m_view.followAppStyle ? chartStyleFromId(AppSettings::instance().chartStyleId())
                                 : m_view.style;
}

QVector<WidgetViewOption> StyledChartWidget::viewOptions() const {
    return chartViewOptionList(m_view, viewFeatures());
}

QJsonObject StyledChartWidget::viewConfigWith(const QString& id, const QVariant& value) const {
    return chartViewOptionsToJson(withChartViewOption(m_view, id, value));
}

void StyledChartWidget::setViewConfig(const QJsonObject& view) {
    m_view = parseChartViewOptions(view);
    update();
}

void StyledChartWidget::applyViewFromConfig(const QJsonObject& config) {
    m_view = parseChartViewOptions(config.value(QLatin1String("view")).toObject());
}

void StyledChartWidget::scheduleRepaint() {
    if (m_repaintPending) {
        return;
    }
    m_repaintPending = true;
    const auto repaint = [this] {
        m_repaintPending = false;
        update();
    };
    if (m_ownRepaintIntervalMs >= 0) {
        QTimer::singleShot(m_ownRepaintIntervalMs, this, repaint);
    } else {
        RepaintClock::instance().request(this, repaint);
    }
}

// --- ChartWidgetBase -----------------------------------------------------

ChartWidgetBase::ChartWidgetBase(QWidget* parent) : StyledChartWidget(parent) {
    // Needed for mouseMoveEvent() to fire on plain cursor movement (no
    // button held) -- that's how the hover crosshair tracks the mouse across
    // the plot.
    setMouseTracking(true);
}

void ChartWidgetBase::setConfig(const QJsonObject& config) {
    const ChartConfig newConfig = parseChartConfig(config);
    m_seriesBuffers = resizeChartBuffers(m_seriesBuffers, m_config, newConfig);
    // Kept with the buffers; a series new to the chart starts visible.
    const QVector<int> matches = matchingSeries(m_config, newConfig);
    QVector<bool> hidden(matches.size(), false);
    QVector<bool> unseeded(matches.size(), true);
    for (int i = 0; i < matches.size(); ++i) {
        if (matches[i] >= 0) {
            hidden[i] = m_seriesHidden.value(matches[i], false);
            unseeded[i] = m_seriesUnseeded.value(matches[i], true);
        }
    }
    m_seriesHidden = hidden;
    m_seriesUnseeded = unseeded;
    m_config = newConfig;
    m_ownColors.clear();
    for (const ChartSeriesConfig& series : m_config.series) {
        m_ownColors.append(series.color);
    }
    refreshDataColors();
    applyViewFromConfig(config);
    update();
}

void ChartWidgetBase::refreshDataColors() {
    for (int i = 0; i < m_config.series.size() && i < m_ownColors.size(); ++i) {
        m_config.series[i].color = ThemeManager::instance().seriesColor(i, m_ownColors[i]);
    }
}

void ChartWidgetBase::clearChartData() {
    for (TelemetrySeriesBuffer& buffer : m_seriesBuffers) {
        buffer.clear();
    }
    update();
}

void ChartWidgetBase::mouseMoveEvent(QMouseEvent* event) {
    if (m_view.showHoverCrosshair) {
        m_hoverPos = event->position().toPoint();
        m_hasHoverPos = true;
        update();
    }
    DashboardWidget::mouseMoveEvent(event);
}

void ChartWidgetBase::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const QPoint pos = event->position().toPoint();
        for (int i = 0; i < m_legendHitRects.size(); ++i) {
            if (m_legendHitRects[i].contains(pos)) {
                if (i >= m_seriesHidden.size()) {
                    m_seriesHidden.resize(i + 1);
                }
                m_seriesHidden[i] = !m_seriesHidden[i];
                update();
                event->accept();
                return;
            }
        }
    }
    DashboardWidget::mousePressEvent(event);
}

void ChartWidgetBase::leaveEvent(QEvent* event) {
    if (m_hasHoverPos) {
        m_hasHoverPos = false;
        update();
    }
    DashboardWidget::leaveEvent(event);
}

void ChartWidgetBase::appendFieldSample(quint16 fieldId, quint64 timestampUs, double value) {
    if (m_paused) {
        return;
    }
    traceview::appendFieldSample(m_seriesBuffers, m_config, fieldId, timestampUs, value);
    scheduleRepaint();
}

void ChartWidgetBase::onFieldSample(const traceview::TelemetryFieldBinding& binding,
                                    quint64 timestampUs, double value) {
    if (binding.sourceId != m_config.sourceId || binding.topicId != m_config.topicId) {
        return;
    }
    appendFieldSample(binding.fieldId, timestampUs, value);
}

void ChartWidgetBase::seedFromHistory(const FieldHistoryLookup& lookup) {
    const int capacity = chartBufferCapacity(m_config);
    bool changed = false;
    for (int i = 0; i < m_config.series.size() && i < m_seriesBuffers.size(); ++i) {
        if (!m_seriesUnseeded.value(i, false)) {
            continue;
        }
        m_seriesUnseeded[i] = false;
        changed = true;
        TelemetrySeriesBuffer seeded;
        if (const TelemetrySeriesBuffer* history = lookup(m_config.series[i].fieldId)) {
            seeded = *history;
        }
        seeded.setCapacity(capacity);
        m_seriesBuffers[i] = seeded;
    }
    if (changed) {
        update();
    }
}

QVector<QVector<double>> ChartWidgetBase::seriesValues() const {
    QVector<QVector<double>> values;
    values.reserve(m_seriesBuffers.size());
    for (const TelemetrySeriesBuffer& buffer : m_seriesBuffers) {
        values.append(buffer.values());
    }
    return values;
}

ChartWidgetBase::SeriesAxes ChartWidgetBase::seriesAxes() const {
    SeriesAxes axes;
    axes.axisOfSeries.fill(0, m_config.series.size());

    if (!m_config.autoAxis) {
        ChartAxisRequest request;
        if (m_config.yAxisMode == ChartYAxisMode::Fixed) {
            request.range = {m_config.yMin, m_config.yMax, AxisRange::Source::Fixed};
        } else {
            QVector<const TelemetrySeriesBuffer*> buffers;
            QVector<double> declaredMins;
            QVector<double> declaredMaxs;
            for (const TelemetrySeriesBuffer& buffer : m_seriesBuffers) {
                buffers.append(&buffer);
            }
            for (const ChartSeriesConfig& series : m_config.series) {
                declaredMins.append(series.declaredMin);
                declaredMaxs.append(series.declaredMax);
            }
            request.range = seriesDataRange(buffers, declaredMins, declaredMaxs);
        }
        request.title = m_config.yUnit;
        request.configDecimals = m_config.decimals;
        axes.requests.append(request);
        return axes;
    }

    // One axis per unit (ChartConfig::autoAxis), each auto-ranged from its
    // own member series only. Once there's more than one, each axis is
    // tinted with its first series' color so the eye can match "this axis"
    // to "this line" without a separate legend.
    const QVector<ChartAxisGroup> groups = chartAxisGroups(m_config);
    for (int g = 0; g < groups.size(); ++g) {
        const ChartAxisGroup& group = groups[g];
        QVector<const TelemetrySeriesBuffer*> memberBuffers;
        QVector<double> declaredMins;
        QVector<double> declaredMaxs;
        for (int idx : group.seriesIndices) {
            memberBuffers.append(&m_seriesBuffers[idx]);
            declaredMins.append(m_config.series[idx].declaredMin);
            declaredMaxs.append(m_config.series[idx].declaredMax);
            axes.axisOfSeries[idx] = g;
        }
        ChartAxisRequest request;
        request.range = seriesDataRange(memberBuffers, declaredMins, declaredMaxs);
        request.title = group.unit;
        request.configDecimals = m_config.decimals;
        if (groups.size() > 1 && !group.seriesIndices.isEmpty()) {
            request.labelColor = m_config.series[group.seriesIndices.first()].color;
        }
        axes.requests.append(request);
    }
    return axes;
}

void ChartWidgetBase::paintLegends(QPainter& painter, const ChartCartesianLayout& layout,
                                   const QVector<QVector<double>>& values, bool withValues,
                                   const ChartStyle& style, const ChartColors& colors,
                                   const ThemePalette& palette) {
    m_legendHitRects.clear();
    const ChartLegendPlacement placement = m_view.legendPlacement;
    if (placement == ChartLegendPlacement::Hidden) {
        return;
    }
    const QFontMetrics fm(painter.font());
    const QRect& area = layout.area;
    const int rowHeight = layout.legendRowHeight;
    const int rightBound = area.right() - chartOuterPadding();
    const int left = area.left() + chartOuterPadding();

    QStringList names;
    QStringList latest;
    QVector<ChartLegendEntry> entries;
    for (int i = 0; i < m_config.series.size(); ++i) {
        const ChartSeriesConfig& series = m_config.series[i];
        names << seriesDisplayName(series.name, series.fieldId);
        latest << formatLatestValue(i < values.size() ? values[i] : QVector<double>(),
                                    m_config.decimals);
        entries.append({series.color, series.style,
                         i < m_seriesHidden.size() && m_seriesHidden[i]});
    }

    if (placement != ChartLegendPlacement::Outside) {
        // Names and values in two columns, the values left-aligned with the
        // minus sign's room kept (see chartValueSignIndent()).
        m_legendHitRects = paintChartInsetLegend(
            painter, layout.plotRect, placement, entries, names, m_view.legendOpacity, style,
            colors, palette, withValues ? latest : QStringList());
        return;
    }

    // Both rows share one column layout, so both always show the identical
    // set of series; otherwise a series that fits in the name row but not
    // the value row would show a name with no value underneath it.
    const QVector<ChartLegendColumn> columns = chartLegendColumns(
        fm, left, rightBound, m_config.series.size(), {names, latest}, style);

    const int topY = layout.topLegendTop;
    const int bottomY = layout.bottomLegendTop;

    const int hitBottom = (withValues ? bottomY : topY) + rowHeight;
    for (int i = 0; i < m_config.series.size(); ++i) {
        m_legendHitRects.append(i < columns.size() ? QRect(columns[i].x, topY, columns[i].width,
                                                           hitBottom - topY)
                                                   : QRect());
    }

    paintChartLegendRow(painter, topY, rowHeight, columns, entries, names, style, colors,
                        palette);
    if (withValues) {
        paintChartLegendRow(painter, bottomY, rowHeight, columns, entries, latest, style, colors,
                            palette);
    }
}

}  // namespace traceview
