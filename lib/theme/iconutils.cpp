#include "iconutils.h"

#include <QPainter>
#include <QPixmap>
#include <QRect>
#include <QSvgRenderer>

namespace traceview {

namespace {

// Rendered at 4x with a matching devicePixelRatio so HiDPI screens do not
// upscale a blurry bitmap.
constexpr qreal kSupersample = 4.0;

// Renders `renderer`'s SVG into a `size`x`size` (device-independent pixels)
// transparent pixmap at kSupersample native resolution, then replaces every
// opaque pixel with `color` via SourceIn -- the SVG's own colors never reach
// the screen, only its alpha shape (anti-aliased edges included) does.
QPixmap tintedPixmap(QSvgRenderer& renderer, const QColor& color, int size) {
    const int physicalSize = qRound(size * kSupersample);
    QPixmap pixmap(physicalSize, physicalSize);
    pixmap.fill(Qt::transparent);
    pixmap.setDevicePixelRatio(kSupersample);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(QRect(0, 0, size, size), color);
    painter.end();

    return pixmap;
}

QPixmap tintedPixmap(const QString& svgResourcePath, const QColor& color, int size) {
    QSvgRenderer renderer(svgResourcePath);
    return tintedPixmap(renderer, color, size);
}

}  // namespace

QPixmap renderTintedSvg(const QByteArray& svgData, const QColor& color, int size) {
    QSvgRenderer renderer(svgData);
    return tintedPixmap(renderer, color, size);
}

QIcon loadTintedIcon(const QString& svgResourcePath, const QColor& color, int size) {
    return QIcon(tintedPixmap(svgResourcePath, color, size));
}

void drawTintedIcon(QPainter& painter, const QRect& rect, const QString& svgResourcePath,
                     const QColor& color) {
    painter.drawPixmap(rect, tintedPixmap(svgResourcePath, color, rect.width()));
}

}  // namespace traceview
