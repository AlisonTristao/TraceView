#pragma once

// Constants and helpers shared by the dashboardgrid*.cpp files only.

#include "dashboardgrid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include "dashboardcell.h"
#include "dashboardcommands.h"
#include "dashboardwidget.h"
#include "widgetregistry.h"

namespace traceview {
namespace dashboardgrid_detail {
// Both the canvas-edge margin and the gap between two adjacent widgets
// resolve to the same pixel value, computed as a fraction of the canvas's
// *shorter* side (not width/height independently) — that's what keeps the
// on-screen distance identical horizontally and vertically on a non-square
// canvas, and lets it scale with the window instead of sitting at a fixed
// pixel count. usableRect() insets by half of it and itemRect() insets each
// item by the other half, so two touching items end up exactly kGutterPx
// apart, same as an item sitting against the canvas edge.
constexpr double kGutterFraction = 0.01;
constexpr int kMinGutter = 8;
constexpr int kMaxGutter = 32;
// Custom clipboard format for copySelected()/pasteItem() — carries a single
// dashboardItemToJson() object, so paste can reuse the same (de)serializer
// as project save/load instead of a bespoke copy of DashboardItem's fields.
constexpr const char* kClipboardMimeType = "application/x-traceview-dashboarditem+json";
// Logical division counts driving grid-dot painting and drag/resize snap
// granularity, plus the minimum/default item footprints in those same
// cells -- one set per breakpoint. Deliberately independent of window size:
// items are stored as fractions of the canvas width and of one page height
// (see DashboardItem::Geometry), so these only shape interaction feel, never
// item geometry directly. That's what keeps relayout() resize-safe: there is
// no per-window column/row count to go stale and clamp items against.
//
// Phones and tablets get fewer, roughly square columns than a notebook's 60.
// rowsPerPage is the rows one viewport height holds; growing a Small/Medium
// canvas adds rows of the same size. Headerless kinds (controls) get a
// smaller minimum and default footprint.
struct GridSpec {
    int columns;
    int rowsPerPage;
    int minColumns;
    int minRows;
    int minHeaderlessColumns;
    int minHeaderlessRows;
    int defaultColumns;
    int defaultRows;
    int defaultHeaderlessColumns;
    int defaultHeaderlessRows;
};
inline constexpr GridSpec kGridSpecs[kDashboardBreakpointCount] = {
    /* Small  */ {24, 40, 4, 6, 2, 2, 24, 14, 8, 4},
    /* Medium */ {48, 60, 6, 8, 2, 4, 24, 20, 12, 6},
    /* Large  */ {60, 40, 5, 5, 2, 2, 16, 12, 8, 6},
};
inline const GridSpec& gridSpec(DashboardBreakpoint breakpoint) {
    return kGridSpecs[size_t(breakpoint)];
}
// Nearest grid line to `value`, with `cells` lines per unit (columns per
// canvas width, or rows per page).
inline double snapToGrid(double value, int cells) {
    return std::round(value * cells) / cells;
}
// Snap-line multipliers offered for a workspace (see
// DashboardGrid::setGridPrecision()). Each divides the next, so a finer
// setting keeps every line of a coarser one.
constexpr int kMaxGridPrecision = 4;
// Closest the edit-mode dots get, in pixels: past this a fine precision
// paints only every second (fourth...) line's dot, so a 4x grid on a large
// canvas stays a hint of the snap points instead of a gray wash. Snapping
// still uses every line.
constexpr double kMinGridDotSpacing = 6.0;
// Radius of the small dots painted at each grid node in edit mode (see
// paintEvent()) — deliberately subtle, just a hint of the snap points.
// Kept small relative to the grid density above so denser dots don't read
// as visual clutter.
constexpr double kGridDotRadius = 0.9;
// The outermost this-many rings of dots fade toward zero alpha instead of
// stopping at full opacity right at usableRect's edge (see paintEvent()) —
// makes the grid dissolve into the margin instead of a hard cutoff.
constexpr int kGridEdgeFadeCells = 2;
// Tolerance for fraction comparisons (bounds/overlap checks), to absorb
// floating-point rounding from snapping math without treating touching
// edges as overlapping.
constexpr double kEpsilon = 1e-6;
// growCanvasHeight()/shrinkCanvasHeight()'s step size, in pages -- see their
// own comments. The ceiling (kMaxCanvasPages, dashboarditem.h) is a sanity
// cap against runaway clicking, not a meaningful design limit.
constexpr double kCanvasHeightStep = 0.2;
// Written by toJson() as "verticalUnit" -- marks Small/Medium y/height as
// measured in pages (see DashboardItem::Geometry). Projects saved before
// that stored them as fractions of the whole grown canvas instead; fromJson()
// converts those on load.
constexpr const char* kVerticalUnitPage = "page";
}  // namespace dashboardgrid_detail
}  // namespace traceview
