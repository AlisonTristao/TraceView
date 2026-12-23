#include "devicecard.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>

#include "devices/tracekitdialog.h"
#include "traceview/framestyle.h"
#include "traceview/thememanager.h"

namespace traceview {

namespace {
// Same numbers as DashboardCell's header (no dashboard dependency here).
constexpr int kHeaderHeight = 24;
constexpr int kIconSize = 14;
constexpr int kIconMargin = 6;
constexpr int kStatusDotSize = 8;
constexpr int kBodyMargin = 10;
constexpr int kBodyLineHeight = 18;
constexpr int kConnectButtonHeight = 26;
constexpr int kConnectButtonGap = 6;
constexpr int kSignalBarsCount = 5;
constexpr int kSignalIconWidth = 16;
constexpr int kSignalIconHeight = 11;

// Maps an RSSI reading to a 1-5 bar count, same rough dBm bands phone/router
// UIs use for Wi-Fi (this is ESP-NOW, same 2.4 GHz radio characteristics).
// Never 0 -- signalText/signalBarsForRssi are only ever shown for a peer
// confirmed online, so there is always at least a (weak) signal to report.
int signalBarsForRssi(qint8 rssiDbm) {
    if (rssiDbm >= -55) return 5;
    if (rssiDbm >= -65) return 4;
    if (rssiDbm >= -75) return 3;
    if (rssiDbm >= -85) return 2;
    return 1;
}

// Classic ascending-bar Wi-Fi glyph: `level` bars lit in `litColor`, the rest
// dimmed -- same "draw it, don't fake it" approach as drawCommTypeIcon/
// drawGearIcon below.
void drawSignalBars(QPainter& painter, const QRect& r, int level, const QColor& litColor,
                    const QColor& dimColor) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const qreal gap = r.width() * 0.1;
    const qreal barWidth = (r.width() - gap * (kSignalBarsCount - 1)) / kSignalBarsCount;
    for (int i = 0; i < kSignalBarsCount; ++i) {
        const qreal heightFrac = 0.3 + 0.7 * (qreal(i + 1) / kSignalBarsCount);
        const qreal barHeight = r.height() * heightFrac;
        const qreal x = r.left() + i * (barWidth + gap);
        const qreal y = r.bottom() - barHeight;
        painter.setBrush(i < level ? litColor : dimColor);
        const qreal radius = barWidth * 0.25;
        painter.drawRoundedRect(QRectF(x, y, barWidth, barHeight), radius, radius);
    }
    painter.restore();
}

// Chip glyph for CommType::Btp. A switch, so a new CommType warns here.
void drawCommTypeIcon(QPainter& painter, const QRect& r, CommType type, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(r.topLeft());
    const qreal s = r.width();

    switch (type) {
        case CommType::Btp: {
            QPen pinPen(color, 1.3);
            pinPen.setCapStyle(Qt::FlatCap);
            painter.setPen(pinPen);
            constexpr int kPins = 3;
            for (int i = 0; i < kPins; ++i) {
                const qreal y = s * (0.2 + i * 0.3);
                painter.drawLine(QPointF(0, y), QPointF(s * 0.14, y));
                painter.drawLine(QPointF(s * 0.86, y), QPointF(s, y));
            }
            painter.setPen(QPen(color, 1.3));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(s * 0.14, s * 0.1, s * 0.72, s * 0.8), s * 0.12,
                                    s * 0.12);
            break;
        }
    }
    painter.restore();
}

// A copy of DashboardCell's gear (no dashboard dependency here).
void drawGearIcon(QPainter& painter, const QRect& r, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(r.center());
    const qreal s = r.width();
    const qreal bodyRadius = s * 0.28;
    const qreal toothOuterRadius = s * 0.44;

    QPen toothPen(color, s * 0.12);
    toothPen.setCapStyle(Qt::FlatCap);
    painter.setPen(toothPen);
    constexpr int kTeeth = 6;
    for (int i = 0; i < kTeeth; ++i) {
        painter.save();
        painter.rotate(360.0 / kTeeth * i);
        painter.drawLine(QPointF(0, -bodyRadius), QPointF(0, -toothOuterRadius));
        painter.restore();
    }

    painter.setPen(QPen(color, 1.3));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QPointF(0, 0), bodyRadius, bodyRadius);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(QPointF(0, 0), bodyRadius * 0.32, bodyRadius * 0.32);
    painter.restore();
}

// "<>" code-bracket glyph for the script icon -- same "draw it, don't fake
// it" procedural approach as drawGearIcon() just above.
void drawScriptIcon(QPainter& painter, const QRect& r, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(r.topLeft());
    const qreal s = r.width();

    QPen pen(color, s * 0.12);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    const qreal midY = s * 0.5;
    const qreal apexInset = s * 0.16;
    painter.drawLine(QPointF(s * 0.42, s * 0.16), QPointF(apexInset, midY));
    painter.drawLine(QPointF(apexInset, midY), QPointF(s * 0.42, s * 0.84));

    painter.drawLine(QPointF(s * 0.58, s * 0.16), QPointF(s - apexInset, midY));
    painter.drawLine(QPointF(s - apexInset, midY), QPointF(s * 0.58, s * 0.84));

    painter.restore();
}
// Three slider tracks with their knobs: the TraceKit panel (settings,
// Wi-Fi, actions) -- same procedural style as the gear and script icons.
void drawToolsIcon(QPainter& painter, const QRect& r, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(r.topLeft());
    const qreal s = r.width();
    QPen pen(color, s * 0.10);
    pen.setCapStyle(Qt::RoundCap);
    painter.setPen(pen);
    const qreal knobs[3] = {0.32, 0.68, 0.45};
    for (int i = 0; i < 3; ++i) {
        const qreal y = s * (0.22 + 0.28 * i);
        painter.drawLine(QPointF(s * 0.12, y), QPointF(s * 0.88, y));
        painter.setBrush(color);
        painter.drawEllipse(QPointF(s * knobs[i], y), s * 0.09, s * 0.09);
        painter.setBrush(Qt::NoBrush);
    }
    painter.restore();
}
}  // namespace

DeviceCard::DeviceCard(QWidget* parent) : QWidget(parent), m_connectButton(new QPushButton(this)) {
    setFixedSize(kDeviceCardSize);
    m_connectButton->setObjectName(QStringLiteral("deviceConnectButton"));
    connect(m_connectButton, &QPushButton::clicked, this,
            [this] { emit connectToggleRequested(m_device.id); });
    refreshConnectButton();
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const ThemePalette&) { update(); });
}

void DeviceCard::setDevice(const Device& device) {
    m_device = device;
    refreshConnectButton();
    update();
}

void DeviceCard::setConnectionWanted(bool wanted) {
    if (m_connectionWanted == wanted) {
        return;
    }
    m_connectionWanted = wanted;
    refreshConnectButton();
}

void DeviceCard::refreshConnectButton() {
    const bool active = m_device.connected || m_connectionWanted;
    m_connectButton->setText(m_device.connected ? tr("Disconnect")
                             : active           ? tr("Stop")
                                                : tr("Connect"));
    // Nothing to dial until some link has a target.
    bool reachable = active;
    for (int i = 0; !reachable && i < deviceLinkCount(m_device); ++i) {
        const DeviceLink link = deviceLinkAt(m_device, i);
        reachable = deviceLinkConfigured(link) ||
                    (link.autoTarget && !m_device.robotName.isEmpty());
    }
    m_connectButton->setEnabled(reachable);
    const int buttonWidth = m_connectButton->sizeHint().width();
    m_connectButton->setGeometry(width() - kBodyMargin - buttonWidth,
                                 height() - kBodyMargin - kConnectButtonHeight, buttonWidth,
                                 kConnectButtonHeight);
}

void DeviceCard::setCachedInfo(const QVector<DeviceInfoRecord>& info) {
    m_cachedInfo = info;
    update();
}

void DeviceCard::setScriptOff(bool off) {
    if (m_scriptOff == off) {
        return;
    }
    m_scriptOff = off;
    update();
}

void DeviceCard::setSelected(bool selected) {
    if (m_selected == selected) {
        return;
    }
    m_selected = selected;
    update();
}

QRect DeviceCard::headerRect() const {
    return QRect(0, 0, width(), kHeaderHeight);
}

QRect DeviceCard::gearButtonRect() const {
    const QRect header = headerRect();
    const int y = (header.height() - kIconSize) / 2;
    return QRect(header.right() - kIconMargin - kIconSize + 1, y, kIconSize, kIconSize);
}

QRect DeviceCard::scriptButtonRect() const {
    const QRect gear = gearButtonRect();
    return QRect(gear.left() - kIconMargin - kIconSize, gear.top(), kIconSize, kIconSize);
}

QRect DeviceCard::toolsButtonRect() const {
    const QRect script = scriptButtonRect();
    return QRect(script.left() - kIconMargin - kIconSize, script.top(), kIconSize, kIconSize);
}

bool DeviceCard::hasTools() const {
    return isTraceKitDevice(m_device.reportedInfo) || isTraceKitDevice(m_cachedInfo);
}

QRect DeviceCard::statusDotRect() const {
    // Same placement math paintEvent() uses to lay out the header row: comm-
    // type icon first, then the dot immediately after it.
    const QRect iconRect(kIconMargin, (kHeaderHeight - kIconSize) / 2, kIconSize, kIconSize);
    const int left = iconRect.right() + kIconMargin;
    return QRect(left, (kHeaderHeight - kStatusDotSize) / 2, kStatusDotSize, kStatusDotSize);
}

void DeviceCard::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const ThemePalette& palette = ThemeManager::instance().currentTheme();

    // Same frame style (shape, outline width, borderless) as DashboardCell's
    // BorderOverlay (see dashboard/dashboardcell.cpp), and the same inset by
    // the selection stroke width.
    const FrameStyle& frame = ThemeManager::instance().currentFrameStyle();
    constexpr qreal kInset = kFrameSelectionWidth / 2.0;
    const QPainterPath outline =
        frameShapePath(QRectF(rect()).adjusted(kInset, kInset, -kInset, -kInset), frame);
    painter.fillPath(outline, palette.surface);
    if (frame.idleOutline && frame.borderWidth > 0.0) {
        painter.setPen(QPen(palette.border, frame.borderWidth));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(outline);
    }

    painter.save();
    painter.setClipPath(outline);
    painter.fillRect(headerRect(), palette.surfaceAlt);
    painter.restore();

    const QColor headerFg = palette.textPrimary;
    QRect textRect = headerRect().adjusted(kIconMargin, 0, -kIconMargin, 0);

    const QRect iconRect(kIconMargin, (kHeaderHeight - kIconSize) / 2, kIconSize, kIconSize);
    drawCommTypeIcon(painter, iconRect, m_device.commType, headerFg);
    textRect.setLeft(iconRect.right() + kIconMargin);

    // Connection dot: red offline, amber no session yet, green live. Also
    // the connectToggleRequested() click target.
    const DeviceLinkState linkState = deviceLinkState(m_device);
    // In recovery: up but out of the app -- amber, not the plain-offline red.
    const bool inRecovery =
        linkState == DeviceLinkState::Offline && !m_device.recoveryAddress.isEmpty();
    const QColor dotColor = inRecovery                                ? palette.warning
                            : (linkState == DeviceLinkState::Live)    ? palette.success
                            : (linkState == DeviceLinkState::Offline ||
                               linkState == DeviceLinkState::KeyRejected) ? palette.danger
                                                                     : palette.warning;
    const QRect dotRect = statusDotRect();
    painter.setPen(Qt::NoPen);
    painter.setBrush(dotColor);
    painter.drawEllipse(dotRect);
    textRect.setLeft(dotRect.right() + kIconMargin);

    // Wider than kIconMargin (unlike the gap the other header elements use)
    // -- the script icon sits close enough to a long, elided title that the
    // default margin read as crowded.
    textRect.setRight((hasTools() ? toolsButtonRect() : scriptButtonRect()).left() - kIconMargin * 2);
    if (hasTools()) {
        drawToolsIcon(painter, toolsButtonRect(), headerFg);
    }
    drawScriptIcon(painter, scriptButtonRect(), m_scriptOff ? palette.warning : headerFg);
    drawGearIcon(painter, gearButtonRect(), headerFg);

    // Signal: hub child links only, once the robot is confirmed online (an
    // old RSSI would mislead). 1-2 bars are red. Judged by the link in use.
    const Device inUse = effectiveDevice(m_device);
    const bool showSignal = inUse.transportType == TransportType::HubChannel &&
                            m_device.peerPresenceKnown && m_device.peerOnline;
    QString signalText;
    int signalLevel = 0;
    QColor signalColor = palette.textSecondary;
    QRect signalTextRect;
    QRect signalIconRect;
    if (showSignal) {
        signalText = tr("%1 dBm").arg(m_device.peerRssi);
        signalLevel = signalBarsForRssi(m_device.peerRssi);
        signalColor = (signalLevel <= 2) ? palette.danger : palette.textSecondary;

        const QFontMetrics signalMetrics(painter.font());
        const int signalWidth = signalMetrics.horizontalAdvance(signalText);
        signalTextRect = textRect;
        signalTextRect.setLeft(textRect.right() - signalWidth);
        signalIconRect = QRect(signalTextRect.left() - kIconMargin - kSignalIconWidth,
                               (kHeaderHeight - kSignalIconHeight) / 2, kSignalIconWidth,
                               kSignalIconHeight);
        textRect.setRight(signalIconRect.left() - kIconMargin);
    }

    painter.setPen(headerFg);
    QFont titleFont = painter.font();
    titleFont.setBold(true);
    painter.setFont(titleFont);
    const QFontMetrics titleMetrics(titleFont);
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                     titleMetrics.elidedText(m_device.name, Qt::ElideRight, textRect.width()));

    if (showSignal) {
        drawSignalBars(painter, signalIconRect, signalLevel, signalColor, palette.border);
        QFont signalFont = titleFont;
        signalFont.setBold(false);
        painter.setFont(signalFont);
        painter.setPen(signalColor);
        painter.drawText(signalTextRect, Qt::AlignVCenter | Qt::AlignRight, signalText);
    }

    // Body: the reported info, then the reported BTP version/ID if any.
    const QRect body =
        rect().adjusted(kBodyMargin, kHeaderHeight + kBodyMargin, -kBodyMargin,
                        -(kBodyMargin + kConnectButtonHeight + kConnectButtonGap));
    QFont bodyFont = painter.font();
    bodyFont.setBold(false);
    painter.setFont(bodyFont);
    const QFontMetrics bodyMetrics(bodyFont);

    QString reportedLine =
        m_device.btpVersion.isEmpty()
            ? (m_device.btpId.isEmpty() ? QString() : tr("ID %1").arg(m_device.btpId))
            : (m_device.btpId.isEmpty()
                   ? tr("v%1").arg(m_device.btpVersion)
                   : tr("v%1 \xC2\xB7 ID %2").arg(m_device.btpVersion, m_device.btpId));
    // Name the amber state in words, not just a dot colour.
    if (inRecovery) {
        reportedLine = tr("in recovery mode at %1").arg(m_device.recoveryAddress);
    } else if (linkState == DeviceLinkState::KeyRejected) {
        reportedLine = tr("wrong password: can't read the device");
    } else if (linkState == DeviceLinkState::TransportOnly) {
        reportedLine = tr("port open, waiting for BTP session");
    } else if (inUse.transportType == TransportType::HubChannel &&
               linkState == DeviceLinkState::PeerStale) {
        reportedLine = m_device.peerPresenceKnown
                           ? tr("hub link up, no data from robot")
                           : tr("hub link up, locating robot…");
    }
    // With several ways to connect, say which one is in use.
    if (deviceLinkCount(m_device) > 1 && m_device.connected) {
        const QString via = tr("via %1").arg(transportTypeLabel(inUse.transportType));
        reportedLine =
            reportedLine.isEmpty() ? via : via + QString::fromUtf8(" \xC2\xB7 ") + reportedLine;
    }
    // Nothing live: what the last connection reported, dimmed and said so.
    const bool fromCache = m_device.reportedInfo.isEmpty() && !m_cachedInfo.isEmpty();
    // Not in recovery either: that line is the news, and the note would push
    // it off the card.
    if (fromCache && linkState != DeviceLinkState::KeyRejected && !inRecovery) {
        // Said even beside a session line: info that is not live must never
        // read as the device's current state.
        const QString saved = tr("saved from the last connection");
        reportedLine =
            reportedLine.isEmpty() ? saved : saved + QString::fromUtf8(" \xC2\xB7 ") + reportedLine;
    }
    // First, so it is never the part that gets elided; the script icon opens
    // the editor, which offers to run it.
    if (m_scriptOff && !inRecovery) {
        const QString off = tr("script off");
        reportedLine =
            reportedLine.isEmpty() ? off : off + QString::fromUtf8(" \xC2\xB7 ") + reportedLine;
    }
    const int reportedHeight = reportedLine.isEmpty() ? 0 : kBodyLineHeight + 4;

    // What the device says about itself (its manifest's source_info:
    // firmware, chip, partition...), one "label: value" line each, as many
    // as fit. The name is left out -- it is already the card's title.
    painter.setPen(fromCache ? palette.textSecondary : palette.textPrimary);
    const QRect infoRect(body.left(), body.top(), body.width(), body.height() - reportedHeight);
    int lineTop = infoRect.top();
    for (const DeviceInfoRecord& entry : fromCache ? m_cachedInfo : m_device.reportedInfo) {
        if (entry.key == QLatin1String("name") || entry.value.trimmed().isEmpty()) {
            continue;
        }
        if (lineTop + kBodyLineHeight > infoRect.bottom() + 1) {
            break;
        }
        const QString label = entry.label.isEmpty() ? entry.key : entry.label;
        const QRect lineRect(infoRect.left(), lineTop, infoRect.width(), kBodyLineHeight);
        painter.drawText(lineRect, Qt::AlignVCenter | Qt::AlignLeft,
                         bodyMetrics.elidedText(tr("%1: %2").arg(label, entry.value.trimmed()),
                                                Qt::ElideRight, lineRect.width()));
        lineTop += kBodyLineHeight;
    }

    if (!reportedLine.isEmpty()) {
        painter.setPen(palette.textSecondary);
        const QRect reportedRect(body.left(), body.bottom() - kBodyLineHeight, body.width(),
                                 kBodyLineHeight);
        painter.drawText(
            reportedRect, Qt::AlignVCenter | Qt::AlignLeft,
            bodyMetrics.elidedText(reportedLine, Qt::ElideRight, reportedRect.width()));
    }

    // Selection border, drawn last so the header fill does not notch it.
    if (m_selected) {
        painter.setPen(QPen(palette.accent, kFrameSelectionWidth));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(outline);
    }
}

void DeviceCard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (gearButtonRect().contains(event->position().toPoint())) {
        emit configRequested(m_device.id);
        event->accept();
        return;
    }
    if (scriptButtonRect().contains(event->position().toPoint())) {
        emit scriptRequested(m_device.id);
        event->accept();
        return;
    }
    if (hasTools() && toolsButtonRect().contains(event->position().toPoint())) {
        emit toolsRequested(m_device.id);
        event->accept();
        return;
    }
    // Inflated a few px past the dot's tiny 8x8 paint size -- an 8px target
    // is otherwise unreasonably fussy to hit deliberately.
    if (statusDotRect().adjusted(-4, -4, 4, 4).contains(event->position().toPoint())) {
        emit connectToggleRequested(m_device.id);
        event->accept();
        return;
    }
    emit selectRequested(m_device.id);
    event->accept();
}

}  // namespace traceview
