#pragma once

#include <QByteArray>
#include <QColor>
#include <QIcon>
#include <QString>

class QPainter;
class QPixmap;
class QRect;

namespace traceview {

// Loads an SVG resource tinted to `color` (only its alpha shape is kept).
// `size` is the side in device-independent pixels.
QIcon loadTintedIcon(const QString& svgResourcePath, const QColor& color, int size);

// loadTintedIcon(), painted straight into a paintEvent.
void drawTintedIcon(QPainter& painter, const QRect& rect, const QString& svgResourcePath,
                     const QColor& color);

// Same tinting again, from in-memory SVG markup instead of a resource path --
// for IconLibrary's user-pickable glyphs, which all live in one JSON blob
// rather than as individual resource files.
QPixmap renderTintedSvg(const QByteArray& svgData, const QColor& color, int size);

}  // namespace traceview
