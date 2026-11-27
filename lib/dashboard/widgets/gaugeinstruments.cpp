// Analog gauge faces: meter, round dial, VU, edgewise, counter, displays.

#include "chartwidgets.h"

#include <QConicalGradient>
#include <QCoreApplication>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

#include "dashboard/widgets/controlpainting.h"
#include "traceview/fontmanager.h"

#include "chartwidgets_p.h"
#include "gaugepainting_p.h"

namespace traceview {

using namespace chartwidgets_detail;
using namespace gauge_detail;

namespace {

// --- Analog instruments ------------------------------------------------------
//
// The analog gauge shapes (Meter, Dial, VU, Edgewise, Counter) are panel
// hardware: a dark metal bezel with screws that fills the card, and a dial
// face, needle and red zone in fixed colors -- a real instrument's face
// doesn't change with the room. They share paintInstrumentBezel() and the
// constants below; only the face differs.
const QColor kMeterBezelEdge(0x48, 0x48, 0x48);

const QColor kMeterFace(0xf1, 0xef, 0xe8);

const QColor kMeterInk(0x22, 0x22, 0x22);

const QColor kMeterRed(0xd2, 0x3b, 0x2e);

const QColor kMeterNeedle(0xb9, 0x1c, 0x1c);

const QColor kCaption(0xc8, 0xc8, 0xc8);

const QColor kVuFaceTop(0xf8, 0xe6, 0xa8);

const QColor kVuFaceBottom(0xe9, 0xc2, 0x63);

const QColor kDrum(0x16, 0x16, 0x16);

const QColor kDrumLight(0x34, 0x34, 0x34);

constexpr double kMeterSweepDeg = 100.0;  // centered on straight up

constexpr double kRedFrom = 0.8;          // the red zone: the top 20% of the range

constexpr double kVuRedFrom = 0.75;

// The dark metal frame of every analog shape, filling `body`: a top-lit
// gradient, a highlight along the top edge and a screw in each corner.
// Returns the face area inside the frame.
QRectF paintInstrumentBezel(QPainter& painter, const QRectF& body) {
    const qreal side = qMin(body.width(), body.height());
    const qreal frame = qBound(6.0, side * 0.075, 16.0);
    const qreal radius = qMin(10.0, frame);
    QLinearGradient metal(body.topLeft(), body.bottomLeft());
    metal.setColorAt(0.0, QColor(0x3e, 0x3e, 0x3e));
    metal.setColorAt(0.45, QColor(0x24, 0x24, 0x24));
    metal.setColorAt(1.0, QColor(0x13, 0x13, 0x13));
    painter.setPen(QPen(kMeterBezelEdge, 1.0));
    painter.setBrush(metal);
    painter.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    painter.setPen(QPen(QColor(255, 255, 255, 46), 1.0));
    painter.drawLine(QPointF(body.left() + radius, body.top() + 1.5),
                     QPointF(body.right() - radius, body.top() + 1.5));
    paintPanelScrews(painter, body, frame * 0.5 + 0.5, qMax(2.0, frame * 0.27));
    return body.adjusted(frame, frame, -frame, -frame);
}

// A face's own scale font: the tick font, sized for a dial of `radius`.
QFont faceFont(const QFont& base, const ChartStyle& style, double radius) {
    QFont font = chartTickFont(base, style);
    font.setPointSizeF(qBound(6.0, font.pointSizeF() * radius / 75.0, 13.0));
    return font;
}

// Name and reading of series `i`, for a caption.
QString instrumentCaption(const GaugePaint& g, int i) {
    if (i >= g.config.series.size()) {
        return QString();
    }
    const GaugeSeriesConfig& series = g.config.series[i];
    return QCoreApplication::translate("ChartWidgets", "%1  %2")
        .arg(seriesDisplayName(series.name, series.fieldId),
             gaugeValueText(g.config, g.values.value(i, qQNaN())));
}

// An arc scale on a face: ticks every 2% (longer every 10%), labels at
// the scale's majors, the red zone from `redFrom`, all in kMeterInk.
void paintArcScale(QPainter& painter, const QPointF& pivot, double radius, const GaugeSweep& sweep,
                   const GaugePaint& g, double redFrom) {
    const QRectF arcRect(pivot.x() - radius, pivot.y() - radius, radius * 2.0, radius * 2.0);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(kMeterInk, 1.0));
    painter.drawArc(arcRect, qtAngle(sweep.startDeg), qtAngle(sweep.spanDeg));
    const double redRadius = radius - radius * 0.05;
    painter.setPen(QPen(kMeterRed, qMax(3.0, radius * 0.06), Qt::SolidLine, Qt::FlatCap));
    painter.drawArc(
        QRectF(pivot.x() - redRadius, pivot.y() - redRadius, redRadius * 2.0, redRadius * 2.0),
        qtAngle(sweep.startDeg + sweep.spanDeg * redFrom),
        qtAngle(sweep.spanDeg * (1.0 - redFrom)));
    for (int i = 0; i <= 50; ++i) {
        const double len = i % 10 == 0 ? radius * 0.14 : i % 5 == 0 ? radius * 0.1 : radius * 0.06;
        painter.setPen(QPen(kMeterInk, i % 10 == 0 ? 1.3 : 0.8));
        paintGaugeRadialTick(painter, pivot, i / 50.0, radius - len, radius, sweep);
    }
    const GaugeScale scale = gaugeScale(g.config, g.style, true);
    const QFont font = faceFont(painter.font(), g.style, radius);
    painter.save();
    painter.setFont(font);
    painter.setPen(kMeterInk);
    const QFontMetricsF fm(font);
    for (int t = 0; t < scale.majors.size() && t < scale.labels.size(); ++t) {
        const QPointF at = pointOnGaugeArc(pivot, radius * 0.7, scale.majors[t], sweep);
        const double w = fm.horizontalAdvance(scale.labels[t]) + 2.0;
        painter.drawText(QRectF(at.x() - w / 2.0, at.y() - fm.height() / 2.0, w, fm.height()),
                         Qt::AlignCenter, scale.labels[t]);
    }
    painter.restore();
}

// The needles over a scale: one per series with a value, the first dark
// red, the others in their series color; last series first so the first
// one ends on top.
void paintNeedles(QPainter& painter, const QPointF& pivot, double length, double tail,
                  const GaugeSweep& sweep, const GaugePaint& g, double width) {
    for (int i = g.config.series.size() - 1; i >= 0; --i) {
        const double value = i < g.shown.size() ? g.shown[i] : qQNaN();
        if (qIsNaN(value)) {
            continue;
        }
        const double f = gaugeFraction(g.config, value);
        const QColor color = i == 0 ? kMeterNeedle : g.config.series[i].color;
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(pointOnGaugeArc(pivot, -tail, f, sweep),
                         pointOnGaugeArc(pivot, length, f, sweep));
    }
}

void paintCaption(QPainter& painter, const QRectF& rect, const QString& text) {
    painter.save();
    painter.setPen(kCaption);
    const QFontMetricsF fm(painter.font());
    painter.drawText(rect, Qt::AlignCenter, fm.elidedText(text, Qt::ElideRight, rect.width()));
    painter.restore();
}

}  // namespace

namespace gauge_detail {

// --- Meter: an analog panel meter -------------------------------------------
//
// The bezel fills the card; inside it a light face with a 100 degree scale,
// a red zone and a needle per series, and the first series' name and
// reading under the face, on the bezel.
void paintGaugeMeter(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const QRectF body = QRectF(area).adjusted(4, 4, -4, -4);
    if (body.width() < 60.0 || body.height() < 50.0) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QRectF face = paintInstrumentBezel(painter, body);
    const QFontMetricsF fm(painter.font());
    const QRectF caption(face.left(), face.bottom() - fm.height() - 2.0, face.width(),
                         fm.height() + 2.0);
    face.setBottom(caption.top() - 4.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(kMeterFace);
    painter.drawRoundedRect(face, 3.0, 3.0);

    painter.save();
    painter.setClipRect(face);
    const QPointF pivot(face.center().x(), face.bottom() - face.height() * 0.1);
    const double radius = qMin(face.height() * 0.8, face.width() * 0.6);
    const GaugeSweep sweep{90.0 + kMeterSweepDeg / 2.0, -kMeterSweepDeg};
    paintArcScale(painter, pivot, radius, sweep, g, kRedFrom);
    if (!g.config.unit.isEmpty()) {
        painter.setFont(faceFont(painter.font(), g.style, radius));
        painter.setPen(kMeterInk);
        painter.drawText(QRectF(face.left(), pivot.y() - radius * 0.45, face.width(),
                                QFontMetricsF(painter.font()).height()),
                         Qt::AlignCenter, g.config.unit);
    }
    paintNeedles(painter, pivot, radius - 3.0, 0.0, sweep, g, qMax(1.5, radius * 0.025));
    painter.setPen(Qt::NoPen);
    painter.setBrush(kMeterInk);
    painter.drawEllipse(pivot, radius * 0.07, radius * 0.07);
    painter.restore();

    paintCaption(painter, caption, instrumentCaption(g, 0));
    painter.restore();
}

// --- Dial: a round panel gauge, like a manometer -----------------------------
//
// A square bezel with a chrome ring and a round light face: a 270 degree
// scale from the bottom left to the bottom right, a red zone, a needle per
// series with a counterweight tail, and the first series' reading in a
// small window low on the face.
void paintGaugeRoundDial(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const QRectF inner = QRectF(area).adjusted(4, 4, -4, -4);
    const double side = qMin(inner.width(), inner.height());
    if (side < 60.0) {
        return;
    }
    // Square, centered: a round dial in a square plate.
    QRectF body(0, 0, inner.width(), inner.height());
    if (inner.width() > inner.height() * 1.15) {
        body.setWidth(inner.height() * 1.15);
    } else if (inner.height() > inner.width() * 1.15) {
        body.setHeight(inner.width() * 1.15);
    }
    body.moveCenter(inner.center());
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF face = paintInstrumentBezel(painter, body);
    const QPointF c = face.center();
    const double ring = qMin(face.width(), face.height()) / 2.0 - 1.0;

    QConicalGradient chrome(c, 45.0);
    chrome.setColorAt(0.0, QColor(0xe8, 0xe8, 0xe8));
    chrome.setColorAt(0.25, QColor(0x8a, 0x8a, 0x8a));
    chrome.setColorAt(0.5, QColor(0xd8, 0xd8, 0xd8));
    chrome.setColorAt(0.75, QColor(0x70, 0x70, 0x70));
    chrome.setColorAt(1.0, QColor(0xe8, 0xe8, 0xe8));
    painter.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
    painter.setBrush(chrome);
    painter.drawEllipse(c, ring, ring);
    const double faceRadius = ring * 0.9;
    painter.setBrush(kMeterFace);
    painter.drawEllipse(c, faceRadius, faceRadius);

    const GaugeSweep sweep{225.0, -270.0};
    const double radius = faceRadius * 0.86;
    paintArcScale(painter, c, radius, sweep, g, kRedFrom);

    const QFont font = faceFont(painter.font(), g.style, radius);
    painter.setFont(font);
    const QFontMetricsF fm(font);
    painter.setPen(kMeterInk);
    if (!g.config.unit.isEmpty()) {
        painter.drawText(QRectF(c.x() - radius, c.y() - radius * 0.42, radius * 2.0, fm.height()),
                         Qt::AlignCenter, g.config.unit);
    }
    // The reading, in a small window low on the face.
    const QString text = gaugeValueText(g.config, g.values.value(0, qQNaN()));
    const double windowW = fm.horizontalAdvance(text) + 10.0;
    const QRectF window(c.x() - windowW / 2.0, c.y() + radius * 0.42, windowW, fm.height() + 4.0);
    painter.setPen(QPen(QColor(0x9a, 0x9a, 0x9a), 1.0));
    painter.setBrush(QColor(0xff, 0xff, 0xff));
    painter.drawRoundedRect(window, 2.0, 2.0);
    painter.setPen(kMeterInk);
    painter.drawText(window, Qt::AlignCenter, text);

    paintNeedles(painter, c, radius * 0.92, radius * 0.18, sweep, g, qMax(1.6, radius * 0.03));
    QRadialGradient cap(QPointF(c.x() - radius * 0.03, c.y() - radius * 0.03), radius * 0.1);
    cap.setColorAt(0.0, QColor(0x6a, 0x6a, 0x6a));
    cap.setColorAt(1.0, QColor(0x14, 0x14, 0x14));
    painter.setPen(Qt::NoPen);
    painter.setBrush(cap);
    painter.drawEllipse(c, radius * 0.08, radius * 0.08);
    painter.restore();
}

// --- VU: a backlit VU meter per series, side by side ------------------------
//
// Each one its own bezel: a warm amber face, a scale whose pivot sits below
// the window (so only the top of the swing shows), the red zone over the
// top quarter, "VU" on the face and the series name under it.
void paintGaugeVu(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const int count = qBound(1, int(g.config.series.size()), 4);
    const QRectF inner = QRectF(area).adjusted(4, 4, -4, -4);
    constexpr double kGap = 6.0;
    const double width = (inner.width() - kGap * (count - 1)) / count;
    if (width < 60.0 || inner.height() < 50.0) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetricsF captionFm(painter.font());
    // A VU meter is wider than tall: past that the extra height is left
    // around it, centered, instead of stretching the face into a slot.
    const double height = qMin(inner.height(), width * 0.9);
    const double top = inner.top() + (inner.height() - height) / 2.0;
    for (int i = 0; i < count; ++i) {
        const QRectF body(inner.left() + i * (width + kGap), top, width, height);
        QRectF face = paintInstrumentBezel(painter, body);
        const QRectF caption(face.left(), face.bottom() - captionFm.height() - 2.0, face.width(),
                             captionFm.height() + 2.0);
        face.setBottom(caption.top() - 4.0);
        QLinearGradient glow(face.topLeft(), face.bottomLeft());
        glow.setColorAt(0.0, kVuFaceTop);
        glow.setColorAt(1.0, kVuFaceBottom);
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawRoundedRect(face, 3.0, 3.0);

        painter.save();
        painter.setClipRect(face);
        const double radius = qMin(face.height() * 1.1, face.width() * 0.7);
        const QPointF pivot(face.center().x(), face.top() + face.height() * 0.18 + radius);
        const GaugeSweep sweep{90.0 + 45.0, -90.0};
        paintArcScale(painter, pivot, radius * 0.92, sweep, g, kVuRedFrom);
        QFont vu = faceFont(painter.font(), g.style, radius);
        vu.setItalic(true);
        vu.setBold(true);
        painter.setFont(vu);
        painter.setPen(kMeterInk);
        painter.drawText(QRectF(face.left(), face.bottom() - face.height() * 0.38, face.width(),
                                face.height() * 0.3),
                         Qt::AlignCenter, QStringLiteral("VU"));
        const double value = i < g.shown.size() ? g.shown[i] : qQNaN();
        if (!qIsNaN(value)) {
            painter.setPen(QPen(kMeterInk, qMax(1.2, radius * 0.012), Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(pivot, pointOnGaugeArc(pivot, radius * 0.95,
                                                    gaugeFraction(g.config, value), sweep));
        }
        painter.restore();
        paintCaption(painter, caption, instrumentCaption(g, i));
    }
    painter.restore();
}

// --- Edgewise: a vertical strip meter per series, side by side ---------------
//
// A tall narrow face with a scale down its right side, the red zone along
// the top of it, and a pointer that slides up and down; the series name and
// reading under each, on the bezel.
void paintGaugeEdgewise(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const int count = qBound(1, int(g.config.series.size()), 6);
    const QRectF inner = QRectF(area).adjusted(4, 4, -4, -4);
    constexpr double kGap = 6.0;
    const double width = (inner.width() - kGap * (count - 1)) / count;
    if (width < 44.0 || inner.height() < 90.0) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetricsF captionFm(painter.font());
    const GaugeScale scale = gaugeScale(g.config, g.style, true);
    for (int i = 0; i < count; ++i) {
        const QRectF body(inner.left() + i * (width + kGap), inner.top(), width, inner.height());
        QRectF face = paintInstrumentBezel(painter, body);
        const QRectF caption(face.left() - 4.0, face.bottom() - captionFm.height() - 2.0,
                             face.width() + 8.0, captionFm.height() + 2.0);
        face.setBottom(caption.top() - 4.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(kMeterFace);
        painter.drawRoundedRect(face, 3.0, 3.0);

        const double top = face.top() + 10.0;
        const double bottom = face.bottom() - 10.0;
        const double lineX = face.left() + face.width() * 0.62;
        const auto yAt = [&](double f) { return bottom - (bottom - top) * f; };
        painter.setPen(QPen(kMeterRed, qMax(3.0, face.width() * 0.06), Qt::SolidLine, Qt::FlatCap));
        painter.drawLine(QPointF(lineX + 3.0, yAt(1.0)), QPointF(lineX + 3.0, yAt(kRedFrom)));
        painter.setPen(QPen(kMeterInk, 1.0));
        painter.drawLine(QPointF(lineX, top), QPointF(lineX, bottom));
        for (int k = 0; k <= 50; ++k) {
            const double y = yAt(k / 50.0);
            const double len = k % 10 == 0 ? 8.0 : k % 5 == 0 ? 5.5 : 3.0;
            painter.setPen(QPen(kMeterInk, k % 10 == 0 ? 1.2 : 0.7));
            painter.drawLine(QPointF(lineX - len, y), QPointF(lineX, y));
        }
        QFont font = chartTickFont(painter.font(), g.style);
        font.setPointSizeF(qBound(6.0, font.pointSizeF() * face.width() / 70.0, 10.0));
        painter.save();
        painter.setFont(font);
        painter.setPen(kMeterInk);
        const QFontMetricsF fm(font);
        for (int t = 0; t < scale.majors.size() && t < scale.labels.size(); ++t) {
            const double y = yAt(scale.majors[t]);
            painter.drawText(QRectF(face.left() + 2.0, y - fm.height() / 2.0,
                                    lineX - 10.0 - face.left() - 2.0, fm.height()),
                             Qt::AlignRight | Qt::AlignVCenter, scale.labels[t]);
        }
        painter.restore();

        const double value = i < g.shown.size() ? g.shown[i] : qQNaN();
        if (!qIsNaN(value)) {
            const double y = yAt(gaugeFraction(g.config, value));
            const QColor color = i == 0 ? kMeterNeedle : g.config.series[i].color;
            painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(face.left() + 4.0, y), QPointF(lineX + 6.0, y));
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            painter.drawPolygon(
                QPolygonF({QPointF(lineX + 6.0, y), QPointF(face.right() - 3.0, y - 5.0),
                           QPointF(face.right() - 3.0, y + 5.0)}));
        }
        paintCaption(painter, caption, instrumentCaption(g, i));
    }
    painter.restore();
}

// --- Counter: a mechanical counter per series --------------------------------
//
// Digit drums behind a window in the bezel, white on black, the decimals
// black on white as on an odometer, a row per series with its name on the
// bezel to the left and the unit to the right.
void paintGaugeCounter(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const int count = g.config.series.size();
    const QRectF body = QRectF(area).adjusted(4, 4, -4, -4);
    if (count == 0 || body.width() < 80.0 || body.height() < 40.0) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QFont baseFont = painter.font();
    const QRectF face = paintInstrumentBezel(painter, body);
    // The widest reading the range prints sets the number of drums.
    const auto digitsOf = [&g](double value) {
        return QString::number(qAbs(value), 'f', qMax(0, g.config.decimals));
    };
    QString widest = digitsOf(g.config.max);
    if (digitsOf(g.config.min).size() > widest.size()) {
        widest = digitsOf(g.config.min);
    }
    const bool negative = g.config.min < 0.0;
    const int drums = int(widest.size()) - (g.config.decimals > 0 ? 1 : 0) + (negative ? 1 : 0);
    const double rowHeight = face.height() / count;
    const QFontMetricsF labelFm(painter.font());
    double nameWidth = 0.0;
    for (const GaugeSeriesConfig& series : g.config.series) {
        nameWidth = qMax(nameWidth,
                         labelFm.horizontalAdvance(seriesDisplayName(series.name, series.fieldId)));
    }
    const double unitWidth =
        g.config.unit.isEmpty() ? 0.0 : labelFm.horizontalAdvance(g.config.unit) + 8.0;
    for (int i = 0; i < count; ++i) {
        const QRectF row(face.left(), face.top() + rowHeight * i, face.width(), rowHeight);
        const double drumH = qMin(row.height() * 0.78, 64.0);
        double drumW = drumH * 0.66;
        const double room = row.width() - nameWidth - unitWidth - 16.0;
        if (drumW * drums > room) {
            drumW = qMax(8.0, room / drums);
        }
        const double windowW = drumW * drums + 6.0;
        const QRectF window(row.right() - unitWidth - windowW, row.center().y() - drumH / 2.0 - 3.0,
                            windowW, drumH + 6.0);
        painter.setPen(QPen(QColor(0x0a, 0x0a, 0x0a), 1.0));
        painter.setBrush(QColor(0x08, 0x08, 0x08));
        painter.drawRoundedRect(window, 2.0, 2.0);

        const double value = g.values.value(i, qQNaN());
        QString text = qIsNaN(value)
                           ? QString(drums, QLatin1Char('-'))
                           : QString::number(qAbs(value), 'f', qMax(0, g.config.decimals));
        const int intDigits =
            int(widest.indexOf(QLatin1Char('.')) < 0 ? widest.size()
                                                     : widest.indexOf(QLatin1Char('.')));
        QString whole = text.section(QLatin1Char('.'), 0, 0);
        const QString fraction = text.section(QLatin1Char('.'), 1);
        whole = whole.rightJustified(intDigits, QLatin1Char('0'));
        QString shown = (negative ? QString(value < 0.0 ? QStringLiteral("-") : QStringLiteral(" "))
                                  : QString()) +
                        whole + fraction;
        shown = shown.right(drums).rightJustified(drums, QLatin1Char('0'));
        const int fractionDrums = g.config.decimals > 0 ? g.config.decimals : 0;

        QFont digit = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        digit.setBold(true);
        digit.setPixelSize(qMax(8, int(drumH * 0.62)));
        for (int d = 0; d < drums; ++d) {
            const QRectF drum(window.left() + 3.0 + d * drumW + 0.5, window.top() + 3.0,
                              drumW - 1.0, drumH);
            const bool decimal = d >= drums - fractionDrums;
            QLinearGradient shade(drum.topLeft(), drum.bottomLeft());
            const QColor base = decimal ? QColor(0xee, 0xee, 0xee) : kDrumLight;
            const QColor edge = decimal ? QColor(0x9a, 0x9a, 0x9a) : kDrum;
            shade.setColorAt(0.0, edge);
            shade.setColorAt(0.5, base);
            shade.setColorAt(1.0, edge);
            painter.setPen(Qt::NoPen);
            painter.setBrush(shade);
            painter.drawRect(drum);
            painter.setFont(digit);
            painter.setPen(decimal ? kMeterInk : QColor(0xf2, 0xf2, 0xf2));
            painter.drawText(drum, Qt::AlignCenter, shown.mid(d, 1));
        }
        painter.setFont(baseFont);
        const GaugeSeriesConfig& series = g.config.series[i];
        painter.setPen(kCaption);
        painter.drawText(QRectF(row.left() + 4.0, row.top(), nameWidth + 4.0, row.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         seriesDisplayName(series.name, series.fieldId));
        if (unitWidth > 0.0) {
            painter.drawText(
                QRectF(row.right() - unitWidth + 4.0, row.top(), unitWidth, row.height()),
                Qt::AlignLeft | Qt::AlignVCenter, g.config.unit);
        }
    }
    painter.restore();
}

}  // namespace gauge_detail

namespace {

// --- Display: one 7-segment-like readout per series --------------------------
//
// A black display with the value in the series color over unlit "8"s, the
// same display the Panel slider readout uses (controlpainting.h), name
// above it.
const QColor kDisplayFace(0x05, 0x05, 0x05);

const QColor kDisplayEdge(0x33, 0x33, 0x33);

QString unlitDisplayDigits(const QString& text) {
    QString ghost = text;
    for (QChar& ch : ghost) {
        if (ch.isDigit() || ch == QLatin1Char('-')) {
            ch = QLatin1Char('8');
        }
    }
    return ghost;
}

}  // namespace

namespace gauge_detail {

void paintGaugeDisplays(QPainter& painter, const QRect& area, const GaugePaint& g) {
    const int padding = chartOuterPadding();
    const int count = g.config.series.size();
    if (count == 0) {
        return;
    }
    const QRect inner = area.adjusted(padding, padding, -padding, -padding);
    const QFont baseFont = painter.font();
    const QFontMetrics fm(baseFont);
    const double rowHeight = inner.height() / double(count);
    const double nameHeight = fm.height() + 2.0;
    // Digits sized for the widest value the range can print.
    QString widest = gaugeValueText(g.config, g.config.max);
    const QString low = gaugeValueText(g.config, g.config.min);
    if (low.size() > widest.size()) {
        widest = low;
    }
    QFont digits = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    digits.setBold(true);
    constexpr double kReference = 20.0;
    digits.setPointSizeF(kReference);
    const QFontMetricsF reference(digits);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < count; ++i) {
        const QRectF row(inner.left(), inner.top() + rowHeight * i, inner.width(), rowHeight);
        const GaugeSeriesConfig& series = g.config.series[i];
        painter.setFont(baseFont);
        painter.setPen(g.colors.legendText);
        painter.drawText(QRectF(row.left(), row.top(), row.width(), nameHeight),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         fm.elidedText(seriesDisplayName(series.name, series.fieldId),
                                       Qt::ElideRight, int(row.width())));
        const QRectF box = QRectF(row.left(), row.top() + nameHeight, row.width(),
                                  row.height() - nameHeight - 4.0);
        if (box.height() < 10.0) {
            continue;
        }
        painter.setPen(QPen(kDisplayEdge, 1.0));
        painter.setBrush(kDisplayFace);
        painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 3.0, 3.0);
        const double fit =
            qMin((box.width() - 16.0) / qMax(1.0, reference.horizontalAdvance(widest)),
                 (box.height() - 6.0) / qMax(1.0, reference.height()));
        digits.setPointSizeF(qBound(6.0, kReference * fit, 160.0));
        painter.setFont(digits);
        const QRectF textRect = box.adjusted(8.0, 0.0, -8.0, 0.0);
        QColor ink = series.color;
        QColor ghost = ink;
        ghost.setAlphaF(0.1f);
        const QString text = gaugeValueText(g.config, g.values.value(i, qQNaN()));
        painter.setPen(ghost);
        painter.drawText(textRect, Qt::AlignRight | Qt::AlignVCenter, unlitDisplayDigits(widest));
        painter.setPen(ink);
        painter.drawText(textRect, Qt::AlignRight | Qt::AlignVCenter, text);
    }
    painter.restore();
    painter.setFont(baseFont);
}

}  // namespace gauge_detail

}  // namespace traceview
