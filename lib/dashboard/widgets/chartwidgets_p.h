#pragma once

// Helpers shared by the chart widget .cpp files only.

#include "chartwidgets.h"

#include <QCoreApplication>

namespace traceview {
namespace chartwidgets_detail {

// Free function (file-scope, not a member of any QObject-derived class) --
// tr() isn't callable here, so this and the other user-facing strings below
// use QCoreApplication::translate() with an explicit context instead.
inline QString seriesDisplayName(const QString& name, quint16 fieldId) {
    return name.isEmpty() ? QCoreApplication::translate("ChartWidgets", "Field %1").arg(fieldId)
                          : name;
}

inline CartesianChrome cartesianChrome(const ChartViewOptions& view, const ChartConfig& config,
                                int gridDivisions) {
    CartesianChrome chrome;
    chrome.xTickLabels = view.showXTickLabels;
    chrome.xTitle = view.showXAxisTitle;
    chrome.yTickLabels = view.showYTickLabels;
    chrome.yTitle = view.showYAxisTitle;
    chrome.showGrid = config.showGrid;
    chrome.gridDivisions = gridDivisions;
    chrome.yTickCount = view.yTickCount;
    const bool outside = view.legendPlacement == ChartLegendPlacement::Outside;
    chrome.topLegendRow = outside;
    chrome.bottomLegendRow = outside;
    return chrome;
}

// Baseline pixel Y for value 0 -- the anchor Stem interpolation draws each
// sample's lollipop up/down from, and paintBarSnapshot() anchors each bar
// to. Clamped into plotRect so a fixed Y range that excludes 0 still gives
// Stem/bars a sane, inside-the-plot baseline instead of one computed
// off-screen.
inline qreal zeroBaselineY(const QRect& plotRect, double yMin, double yMax) {
    const double yRange = (yMax - yMin) != 0.0 ? (yMax - yMin) : 1.0;
    const qreal zeroT = qBound(0.0, (0.0 - yMin) / yRange, 1.0);
    return plotRect.bottom() - plotRect.height() * zeroT;
}

}  // namespace chartwidgets_detail
}  // namespace traceview
