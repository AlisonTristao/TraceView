#include "ribbontabbar.h"

#include <QFocusEvent>
#include <QFontMetrics>
#include <QIcon>
#include <QMouseEvent>
#include <QPainter>

#include "ribbon.h"
#include "theme/metrics.h"
#include "traceview/appearance.h"
#include "traceview/theme.h"
#include "traceview/thememanager.h"

namespace traceview {

namespace {
constexpr int kCloseButtonSize = 12;
constexpr int kAccentLineHeight = 2;
// How strongly the hovered tab is washed with the text color, like the
// stylesheet's hover on every other button.
constexpr double kHoverWash = 0.07;

QFont currentTabFont(QFont font) {
    font.setWeight(QFont::DemiBold);
    return font;
}
}  // namespace

RibbonTabBar::RibbonTabBar(QWidget* parent) : QTabBar(parent) {
    setMouseTracking(true);
    setExpanding(false);  // tabSizeHint()'s size, even with room to stretch
    setDrawBase(false);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](const ThemePalette&) { update(); });
}

QSize RibbonTabBar::tabSizeHint(int index) const {
    // Measured in the current tab's heavier font, so selecting a tab never
    // moves its neighbours.
    int width = QFontMetrics(currentTabFont(font())).horizontalAdvance(tabText(index)) +
                2 * kRibbonTabPadding;
    if (tabData(index).toBool()) {
        width += kCloseButtonSize + kSpaceXs;
    }
    return QSize(qBound(kRibbonTabMinWidth, width, kRibbonTabMaxWidth), kRibbonTabHeight);
}

QSize RibbonTabBar::minimumTabSizeHint(int index) const {
    return tabSizeHint(index);
}

void RibbonTabBar::setTabClosable(int index, bool closable) {
    setTabData(index, closable);
    // The "x" makes the tab wider; an icon change is what re-measures it.
    setTabIcon(index, QIcon());
}

QRect RibbonTabBar::closeButtonRect(int index) const {
    if (!tabData(index).toBool()) {
        return QRect();
    }
    const QRect r = tabRect(index);
    return QRect(r.right() - kSpaceS - kCloseButtonSize, r.center().y() - kCloseButtonSize / 2 + 1,
                 kCloseButtonSize, kCloseButtonSize);
}

void RibbonTabBar::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    painter.fillRect(rect(), palette.surfaceAlt);

    for (int i = 0; i < count(); ++i) {
        // A hidden tab is out of QTabBar's layout and hit-testing, but this
        // class paints by hand.
        if (!isTabVisible(i)) {
            continue;
        }
        const QRect r = tabRect(i);
        const bool selected = i == currentIndex();
        const bool enabled = isTabEnabled(i);

        if (!selected && enabled && i == m_hoverIndex) {
            painter.fillRect(r, mixColors(palette.textPrimary, palette.surfaceAlt, kHoverWash));
        }
        if (selected) {
            painter.fillRect(QRect(r.left(), r.bottom() - kAccentLineHeight + 1, r.width(),
                                   kAccentLineHeight),
                             palette.accent);
        }

        const QRect closeRect = closeButtonRect(i);
        painter.setFont(selected ? currentTabFont(font()) : font());
        painter.setPen(enabled ? (selected ? palette.textPrimary : palette.textSecondary)
                               : palette.textDisabled);
        QRect textRect = r.adjusted(kSpaceS, 0, -kSpaceS, 0);
        if (!closeRect.isEmpty()) {
            textRect.setRight(closeRect.left() - kSpaceXs);
        }
        painter.drawText(
            textRect, Qt::AlignCenter,
            painter.fontMetrics().elidedText(tabText(i), Qt::ElideRight, textRect.width()));

        if (hasFocus() && selected && m_keyboardFocus) {
            painter.setPen(QPen(palette.accent, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(r).adjusted(2.5, 2.5, -2.5, -4.5), kRadiusControl,
                                    kRadiusControl);
        }

        if (!closeRect.isEmpty()) {
            const bool hoverClose = i == m_hoverCloseIndex;
            if (hoverClose) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(mixColors(palette.danger, palette.surfaceAlt, 0.2));
                painter.drawRoundedRect(closeRect.adjusted(-2, -2, 2, 2), kRadiusControl,
                                        kRadiusControl);
            }
            QPen xPen(hoverClose ? palette.danger
                                 : (enabled ? palette.textSecondary : palette.textDisabled));
            xPen.setWidthF(1.4);
            painter.setPen(xPen);
            const QRectF xr = QRectF(closeRect).adjusted(2, 2, -2, -2);
            painter.drawLine(xr.topLeft(), xr.bottomRight());
            painter.drawLine(xr.topRight(), xr.bottomLeft());
        }
    }
}

void RibbonTabBar::focusInEvent(QFocusEvent* event) {
    // Outlined only when reached with the keyboard, not after a click.
    m_keyboardFocus =
        event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
    update();
    QTabBar::focusInEvent(event);
}

void RibbonTabBar::mouseMoveEvent(QMouseEvent* event) {
    const int index = tabAt(event->pos());
    int hoverClose = -1;
    for (int i = 0; i < count(); ++i) {
        if (!isTabVisible(i)) {
            continue;
        }
        if (closeButtonRect(i).contains(event->pos())) {
            hoverClose = i;
            break;
        }
    }
    if (index != m_hoverIndex || hoverClose != m_hoverCloseIndex) {
        m_hoverIndex = index;
        m_hoverCloseIndex = hoverClose;
        update();
    }
    QTabBar::mouseMoveEvent(event);
}

void RibbonTabBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        for (int i = 0; i < count(); ++i) {
            if (!isTabVisible(i)) {
                continue;
            }
            if (closeButtonRect(i).contains(event->pos())) {
                emit tabCloseRequested(i);
                return;  // swallowed -- doesn't fall through to tab selection
            }
        }
    }
    QTabBar::mousePressEvent(event);
}

void RibbonTabBar::leaveEvent(QEvent* event) {
    m_hoverIndex = -1;
    m_hoverCloseIndex = -1;
    update();
    QTabBar::leaveEvent(event);
}

}  // namespace traceview
