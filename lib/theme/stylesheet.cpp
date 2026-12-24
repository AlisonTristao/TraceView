#include "stylesheet.h"

#include "metrics.h"
#include "traceview/appearance.h"

#include <QDir>
#include <QFileInfo>
#include <QPainter>
#include <QPixmap>
#include <QPolygon>

namespace traceview {

namespace {

QString cssColor(const QColor& c) {
    if (c.alpha() < 255) {
        return QString("rgba(%1, %2, %3, %4)")
            .arg(c.red())
            .arg(c.green())
            .arg(c.blue())
            .arg(c.alpha());
    }
    return c.name(QColor::HexRgb);
}

// QComboBox::down-arrow (and, below, QSpinBox's up/down-arrow) are pixmap
// subcontrols — border-only CSS triangle tricks that work for normal
// widgets don't reliably render for them, so draw a small filled triangle
// instead (same "draw it, don't fake it with borders" approach as the
// ribbon icons in ribbonicons.cpp) and hand Qt a real image. Qt's style
// sheet url() doesn't understand data: URIs, only actual paths, so the
// themed triangle is written to a temp file each time the stylesheet is
// (re)built and referenced by that path.
QString arrowImagePath(const QColor& color, const QString& fileTag, bool pointingDown) {
    // Named by colour: a given name always holds the same image, so it is
    // written once (not on every restyle), two running instances never
    // fight over one file, and a palette change yields a new url() that
    // Qt's pixmap cache cannot serve stale.
    const QString path = QDir(QDir::tempPath())
                             .filePath(QString("traceview_%1_arrow_%2.png")
                                           .arg(fileTag, color.name(QColor::HexArgb).mid(1)));
    if (QFileInfo::exists(path)) {
        return path;
    }
    constexpr int kSize = 10;
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    const QPolygon triangle =
        pointingDown
            ? QPolygon({QPoint(1, 3), QPoint(kSize - 1, 3), QPoint(kSize / 2, kSize - 2)})
            : QPolygon({QPoint(1, kSize - 3), QPoint(kSize - 1, kSize - 3), QPoint(kSize / 2, 2)});
    painter.drawPolygon(triangle);
    painter.end();

    pixmap.save(path, "PNG");
    return path;
}

// Same rationale as arrowImagePath above: QCheckBox::indicator:checked is a
// pixmap subcontrol, so the checkmark has to be handed to Qt as an actual
// image rather than drawn via QSS borders.
QString checkImagePath(const QColor& color) {
    const QString path = QDir(QDir::tempPath())
                             .filePath(QString("traceview_check_%1.png")
                                           .arg(color.name(QColor::HexArgb).mid(1)));
    if (QFileInfo::exists(path)) {
        return path;
    }
    constexpr int kSize = 10;
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(color, 2);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.drawPolyline(QPolygon({QPoint(1, 5), QPoint(4, 8), QPoint(9, 2)}));
    painter.end();

    pixmap.save(path, "PNG");
    return path;
}

}  // namespace

// Left padding of an icon-only side-list row: (52 - 18) / 2 minus the few
// pixels Qt's item view already leaves before a decoration. Measured with
// an offscreen grab of the compact TraceKit panel.
constexpr int kNavCompactItemPadding = 14;

// How far hover and press move a fill. On a touch screen a tapped button
// keeps its hover state until the next tap, so there only press shows.
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
constexpr double kHoverWash = 0.0;
constexpr double kHoverStep = 0.0;
#else
constexpr double kHoverWash = 0.07;
constexpr double kHoverStep = 0.12;
#endif
constexpr double kPressedWash = 0.14;
constexpr double kPressedStep = 0.24;
// Outline of a button or field: between a card's faint border and its text.
constexpr double kControlBorderStrength = 0.5;

QString buildStyleSheet(const ThemePalette& p) {
    QString qss = R"(
QWidget {
    background-color: @background@;
    color: @textPrimary@;
    selection-background-color: @accent@;
    selection-color: @onAccent@;
}

/* DashboardCell paints only its rounded silhouette itself. Leaving the
   global rectangular QWidget background active here creates square corner
   patches over the dotted layout canvas. */
QWidget[dashboardCell="true"] {
    background: transparent;
}

/* LayersPanel/PropertiesPanel float over the dashboard canvas (see
   MainWindow's positionOverlayPanels()) rather than sharing its row via
   layout. Both would otherwise inherit the same @background@ as the canvas
   from the generic QWidget rule above, so any part of the panel not
   covered by its own child widgets (e.g. the empty stretch next to the pin
   button in its top bar) reads as the canvas showing through rather than
   as part of the panel. @surface@ is the tone of every card, and the
   outline runs all the way round (a panel can sit on any edge or float, so
   no single side is "the canvas-facing one"). */
QWidget#layersPanel, QWidget#propertiesPanel, QWidget#notificationPanel {
    background-color: @surface@;
    border: 1px solid @controlBorder@;
}
/* The plain containers inside a panel (its content/toolbar wrappers, the
   scroll area and what it scrolls) would each repaint the canvas's
   @background@ from the generic QWidget rule and hide the panel's own fill,
   so they get the panel's tone themselves. ".QWidget" matches the exact
   class only, so inputs keep their own fill. */
QWidget#layersPanel .QWidget, QWidget#propertiesPanel .QWidget,
QWidget#propertiesPanel QScrollArea, QWidget#notificationPanel .QWidget,
QWidget#notificationPanel QWidget#notificationList {
    background-color: @surface@;
}
/* The layer list fills its whole panel: with its own fill and frame it
   would be the panel's color, and a second outline inside the first. */
QWidget#layersPanel QListWidget {
    background-color: @surface@;
    border: none;
}
/* The notification cards paint themselves (NotificationCardDelegate): the
   list under them is just the panel/page showing through. */
QListWidget#notificationCards {
    background: transparent;
    border: none;
}

/* DockablePanelHeader is the strip a panel gets dragged/docked by (see
   dockablepanelheader.h) -- the tone of the app's other bars and closed off
   by a line, so it reads as a title bar you can grab rather than blending
   into the rest of the panel. */
QWidget#dockablePanelHeader {
    background-color: @surfaceAlt@;
    border-bottom: 1px solid @border@;
}

/* PanelDockController's resize grips (edge strip while docked, corner
   square while floating, see dockresizegrip.h) are invisible until hovered
   -- a permanent visible handle would be one more line competing with the
   canvas/panel content for so little actual width. */
QWidget#dockResizeGrip {
    background-color: transparent;
}
QWidget#dockResizeGrip:hover {
    background-color: @accent@;
}

QMainWindow::separator {
    background-color: @border@;
    width: 1px;
    height: 1px;
}

QMenuBar {
    background-color: @surfaceAlt@;
    border-bottom: 1px solid @border@;
}
QMenuBar::item {
    padding: 4px 10px;
    background: transparent;
}
QMenuBar::item:selected {
    background-color: @hoverFill@;
}

QMenu {
    background-color: @surface@;
    border: 1px solid @border@;
}
QMenu::item {
    padding: 4px 24px 4px 12px;
}
QMenu::item:selected {
    background-color: @accent@;
    color: @onAccent@;
}
QMenu::separator {
    height: 1px;
    background-color: @border@;
    margin: 4px 0;
}

QToolBar {
    background-color: @surface@;
    border-bottom: 1px solid @border@;
    spacing: 4px;
}

QToolButton {
    background-color: transparent;
    color: @textPrimary@;
    border: none;
    border-radius: @radiusControl@px;
    padding: 2px;
    /* No frame; hover and press light the hit box up. A checkable button
       shows its state through
       its glyph (open/closed padlock, enter/exit fullscreen, accent-tinted
       workspace icon...), never through its background.
       outline/selection kill the dotted focus rectangle Qt's native style
       draws around a clicked button's label -- it reads as a stray
       "selected text" box. Repeated on every pseudo-state below because the
       native focus cue (and the QWidget-wide selection-background-color/
       selection-color further up) can otherwise show through once a more
       specific state selector is the one being matched. */
    outline: none;
    selection-background-color: transparent;
    selection-color: @textPrimary@;
}
QToolButton:hover, QToolButton:pressed, QToolButton:checked {
    background-color: transparent;
    color: @textPrimary@;
    border: none;
    outline: none;
    selection-background-color: transparent;
    selection-color: @textPrimary@;
}
QToolButton:hover {
    background-color: @hoverFill@;
}
QToolButton:pressed {
    background-color: @pressedFill@;
}
QToolButton:disabled {
    background-color: transparent;
    color: @textDisabled@;
    outline: none;
}

/* QWidget#statusRow is MainWindow's own m_statusRow -- it replaced the
   native QStatusBar (see MainWindow::showStatusMessage()) so it can live
   inside m_appShell/m_devicePreviewFrame like everything else a Small/
   Medium preview needs to frame, which the native bar (owned by QMainWindow
   itself, outside centralWidget()) could not. Same rule kept for QStatusBar
   too in case anything ever calls statusBar() again -- costs nothing and
   keeps that widget from looking undressed if it does. QWidget#appNavBar
   (MainWindow's m_appNavBar) takes m_statusRow's place in compact chrome,
   so it wears the same bar.
   NOTE: this is inside the QSS string -- QSS only understands block
   comments; a // comment here silently drops every rule after it. */
QStatusBar, QWidget#statusRow, QWidget#appNavBar {
    background-color: @surface@;
    border-top: 1px solid @border@;
    color: @textSecondary@;
}

/* AppNavBar items: icon above a small label; the current tab's item takes
   the accent colour (glyph tinted by AppNavBar::updateIcons()). */
QToolButton#appNavItem {
    background-color: transparent;
    border: none;
    border-radius: 0px;
    padding: 4px 2px;
    color: @textSecondary@;
}
QToolButton#appNavItem:hover, QToolButton#appNavItem:pressed {
    background-color: transparent;
    color: @textSecondary@;
}
QToolButton#appNavItem:checked {
    background-color: transparent;
    color: @accentText@;
}

/* WorkspaceStrip: the chip row above the dashboard canvas. The active
   workspace's chip is filled with the accent tint and outlined in accent. */
QWidget#workspaceStrip {
    background-color: @surface@;
    border-bottom: 1px solid @border@;
}
QScrollArea#workspaceStripScroll, QWidget#workspaceStripBody {
    background: transparent;
    border: none;
}
QToolButton#workspaceChip {
    background-color: @surfaceAlt@;
    border: 1px solid @border@;
    border-radius: 15px;
    padding: 2px 12px;
    color: @textPrimary@;
}
QToolButton#workspaceChip:hover {
    background-color: @hoverFill@;
    border: 1px solid @controlBorder@;
    color: @textPrimary@;
}
QToolButton#workspaceChip:checked {
    background-color: @accentTint@;
    border: 1px solid @accent@;
    color: @textPrimary@;
}

QPushButton {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @controlBorder@;
    border-radius: @radiusControl@px;
    padding: 5px 12px;
    /* See the QToolButton comment above -- outline/selection colors are
       repeated on every pseudo-state so the native focus cue (or the
       QWidget-wide selection-background-color/selection-color) can't show
       through as a stray "selected text" box once a state selector below
       is the one actually matched. */
    outline: none;
    selection-background-color: @surface@;
    selection-color: @textPrimary@;
}
/* A checkable push button conveys its state through its text
   (Pause/Resume, ...), so :checked looks like the resting button. */
QPushButton:hover, QPushButton:pressed, QPushButton:checked {
    background-color: @surface@;
    color: @textPrimary@;
    border-color: @controlBorder@;
    outline: none;
    selection-background-color: @surface@;
    selection-color: @textPrimary@;
}
QPushButton:hover {
    background-color: @buttonHover@;
}
QPushButton:pressed {
    background-color: @buttonPressed@;
}
QPushButton:focus {
    border-color: @accent@;
}
QPushButton:disabled {
    background-color: @surface@;
    color: @textDisabled@;
    border-color: @border@;
    outline: none;
}

/* Variants (DialogChrome::setButtonVariant): "primary" is the one main
   action of a page, "danger" a destructive one. Filled; hover and press
   move the fill away from the label's color, so it only gets easier to
   read. The pseudo-states are listed so these
   win over the plain QPushButton:hover rule above (same specificity, later
   rule wins only when the selector matches as well). */
QPushButton[variant="primary"], QPushButton[variant="primary"]:hover,
QPushButton[variant="primary"]:pressed {
    background-color: @accent@;
    color: @onAccent@;
    border-color: @accent@;
    font-weight: 600;
    selection-background-color: @accent@;
    selection-color: @onAccent@;
}
QPushButton[variant="success"], QPushButton[variant="success"]:hover,
QPushButton[variant="success"]:pressed {
    background-color: @success@;
    color: @onSuccess@;
    border-color: @success@;
}
QPushButton[variant="warning"], QPushButton[variant="warning"]:hover,
QPushButton[variant="warning"]:pressed {
    background-color: @warning@;
    color: @onWarning@;
    border-color: @warning@;
}
QPushButton[variant="danger"], QPushButton[variant="danger"]:hover,
QPushButton[variant="danger"]:pressed {
    background-color: @danger@;
    color: @onDanger@;
    border-color: @danger@;
    selection-background-color: @danger@;
    selection-color: @onDanger@;
}
@variantStates@
QPushButton[variant="primary"]:disabled, QPushButton[variant="success"]:disabled,
QPushButton[variant="warning"]:disabled, QPushButton[variant="danger"]:disabled {
    background-color: @surfaceAlt@;
    color: @textDisabled@;
    border-color: @border@;
}

)"
    // A new literal: MSVC caps a single one at ~16 KB (C2026).
    R"(
/* Headerless dashboard controls (push button/toggle/slider, see
   controlwidgets.cpp) opt into this via a dynamic "dashboardControlPanel"
   property instead of DashboardWidget's default background-color (which
   matches the canvas behind it -- see dashboardcell paintEvent's rounded
   corner). Without a fill that actually contrasts with the canvas, their
   rounded cell border reads as a stray disconnected curve instead of a
   panel once another widget sits nearby. DashboardWidget::setEditModeHint()
   only turns this property on while arranging (Layout) -- in Run it's off,
   so the control blends into the canvas with no background box behind it. */
QWidget[dashboardControlPanel="true"] {
    background-color: @surface@;
}

QLabel {
    background: transparent;
}
QLabel:disabled {
    color: @textDisabled@;
}

QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @controlBorder@;
    border-radius: @radiusControl@px;
    padding: 4px 8px;
}
QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover {
    border-color: @textSecondary@;
}
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
    color: @textDisabled@;
    border-color: @border@;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
    border: 1px solid @accent@;
}

QSpinBox, QDoubleSpinBox {
    padding-right: 20px;
}
QSpinBox::up-button, QDoubleSpinBox::up-button {
    subcontrol-origin: border;
    subcontrol-position: top right;
    width: 18px;
    border-left: 1px solid @border@;
    border-bottom: 1px solid @border@;
    border-top-right-radius: @radiusControl@px;
    background-color: @surfaceAlt@;
}
QSpinBox::down-button, QDoubleSpinBox::down-button {
    subcontrol-origin: border;
    subcontrol-position: bottom right;
    width: 18px;
    border-left: 1px solid @border@;
    border-bottom-right-radius: @radiusControl@px;
    background-color: @surfaceAlt@;
}
QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover {
    background-color: @buttonPressed@;
}
QSpinBox::up-button:pressed, QDoubleSpinBox::up-button:pressed,
QSpinBox::down-button:pressed, QDoubleSpinBox::down-button:pressed {
    background-color: @controlBorder@;
}
QSpinBox::up-button:disabled, QDoubleSpinBox::up-button:disabled,
QSpinBox::down-button:disabled, QDoubleSpinBox::down-button:disabled {
    background-color: @surface@;
}
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {
    image: url("@spinUpArrowUri@");
    width: 8px;
    height: 8px;
}
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
    image: url("@comboArrowUri@");
    width: 8px;
    height: 8px;
}

QComboBox::drop-down {
    subcontrol-origin: padding;
    subcontrol-position: top right;
    width: 24px;
    border: none;
    border-top-right-radius: @radiusControl@px;
    border-bottom-right-radius: @radiusControl@px;
}
QComboBox::down-arrow {
    image: url("@comboArrowUri@");
    width: 10px;
    height: 10px;
}
QComboBox QAbstractItemView {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @border@;
    outline: none;
    selection-background-color: @accent@;
    selection-color: @onAccent@;
}

QGroupBox {
    border: 1px solid @border@;
    border-radius: @radiusCard@px;
    margin-top: 12px;
    padding-top: 8px;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 12px;
    padding: 0 4px;
    color: @textSecondary@;
}

QWidget#ribbon {
    background-color: @surfaceAlt@;
    border-bottom: 1px solid @border@;
}
QWidget#ribbonPage {
    background-color: @surfaceAlt@;
}
QFrame#ribbonGroup {
    background-color: transparent;
    border: 1px solid transparent;
    border-radius: @radiusControl@px;
}

QFrame#sectionDivider {
    background-color: @border@;
    border: none;
}

QTableView {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @border@;
    gridline-color: @border@;
}
QTableView::item:selected {
    background-color: @accent@;
    color: @onAccent@;
}

QListWidget {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @border@;
    outline: none;
}
QListWidget::item {
    padding: 4px;
    outline: none;
}
QListWidget::item:selected {
    background-color: @accent@;
    color: @onAccent@;
    outline: none;
}
QListWidget::item:hover {
    outline: none;
}
QHeaderView::section {
    background-color: @surfaceAlt@;
    color: @textSecondary@;
    border: none;
    border-bottom: 1px solid @border@;
    padding: 4px;
}

QSlider::groove:horizontal {
    background: @surfaceAlt@;
    border: 1px solid @border@;
    height: 6px;
    border-radius: 3px;
    /* Groove is inset 5px top/bottom so the style reserves the full 16px
       (handle diameter) of vertical space for the control -- the handle's
       matching -5px margin below then expands back out to fill exactly
       that reserved space instead of overflowing it and getting clipped
       by the widget's own bounds. */
    margin: 5px 0;
}
QSlider::sub-page:horizontal {
    background: @accent@;
    border-radius: 3px;
}
QSlider::add-page:horizontal {
    background: @surfaceAlt@;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    background: @accent@;
    border: 1px solid @accentHover@;
    width: 16px;
    height: 16px;
    margin: -5px 0;
    border-radius: 8px;
}
QSlider::handle:horizontal:hover {
    background: @accentHover@;
}
QSlider::handle:horizontal:pressed {
    background: @accentPressed@;
}
QSlider::handle:horizontal:disabled {
    background: @textDisabled@;
    border-color: @border@;
}

QCheckBox {
    background: transparent;
    spacing: 6px;
}
QCheckBox::indicator {
    width: 14px;
    height: 14px;
    border: 1px solid @controlBorder@;
    border-radius: @radiusControl@px;
    background-color: @surface@;
}
QCheckBox::indicator:hover {
    border-color: @accentHover@;
}
QCheckBox::indicator:checked {
    background-color: @accent@;
    border-color: @accent@;
    image: url("@checkArrowUri@");
}

/* Thin floating pill: transparent track, handle inset 3px from the edges
   with a radius of half its thickness so both ends are fully rounded. */
QScrollBar:vertical {
    background: transparent;
    width: 12px;
    margin: 0;
}
QScrollBar::handle:vertical {
    background: @textDisabled@;
    border: none;
    min-height: 32px;
    margin: 3px;
    border-radius: 3px;
}
QScrollBar::handle:vertical:hover {
    background: @textSecondary@;
}
QScrollBar::handle:vertical:pressed {
    background: @accent@;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0;
    border: none;
    background: none;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: none;
}

QScrollBar:horizontal {
    background: transparent;
    height: 12px;
    margin: 0;
}
QScrollBar::handle:horizontal {
    background: @textDisabled@;
    border: none;
    min-width: 32px;
    margin: 3px;
    border-radius: 3px;
}
QScrollBar::handle:horizontal:hover {
    background: @textSecondary@;
}
QScrollBar::handle:horizontal:pressed {
    background: @accent@;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0;
    border: none;
    background: none;
}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: none;
}

QAbstractScrollArea::corner {
    background: transparent;
    border: none;
}
/* Works where the bar ends, without the canvas-colored square the generic
   QWidget rule would paint there. */
QSizeGrip {
    background: transparent;
    image: none;
}
)";
    // Second literal: MSVC caps a single string literal at ~16 KB (C2026).
    qss += R"(
/* Text areas, trees and plain list views had no rule and fell back to the
   native look (no border on some platforms, a different fill). Same frame
   as the inputs and tables. QComboBox's popup keeps its own rule above
   (more specific). */
QPlainTextEdit, QTextEdit {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @border@;
    border-radius: @radiusControl@px;
}
QTreeView, QListView {
    background-color: @surface@;
    color: @textPrimary@;
    border: 1px solid @border@;
    outline: none;
}
QTreeView::item:selected, QListView::item:selected {
    background-color: @accent@;
    color: @onAccent@;
}
/* "None" card background (DashboardWidget::setBareCard()): a composite
   dashboard widget (serial monitor, log, chat) drops its views' fill and
   frame too, so its text sits straight on the canvas. */
QWidget[bareCard="true"] .QWidget, QWidget[bareCard="true"] QStackedWidget,
QWidget[bareCard="true"] QPlainTextEdit, QWidget[bareCard="true"] QTextEdit,
QWidget[bareCard="true"] QListView, QWidget[bareCard="true"] QTreeView,
QWidget[bareCard="true"] QTableView {
    background: transparent;
    border: none;
}
QProgressBar {
    background-color: @surfaceAlt@;
    border: none;
    border-radius: 3px;
    text-align: center;
}
QProgressBar::chunk {
    background-color: @accent@;
    border-radius: 3px;
}

/* Dialog chrome -- the widgets of theme/dialogchrome.h, by object name.
   Font sizes are not set here: DialogChrome scales them in code with
   scaledFont() (a pt size in QSS breaks Android's pixel-sized fonts). */
QLabel#dialogTitle {
    color: @textPrimary@;
}
QLabel#dialogSubtitle, QLabel#dialogHint, QLabel#dialogCardTitle {
    color: @textSecondary@;
}
QListWidget#dialogNav {
    background: transparent;
    border: none;
    outline: none;
}
QListWidget#dialogNav::item {
    color: @textSecondary@;
    border-radius: @radiusControl@px;
    padding: 4px 8px;
    margin: 1px 0;
}
/* Icon-only rows (phone width): the side padding above is for icon +
   label; here the left padding puts the 18px icon in the middle of the
   52px list (DialogChrome::kNavCompactWidth), the right one is dropped. */
QListWidget#dialogNav[compact="true"]::item {
    padding: 4px 0 4px @navCompactPad@px;
}
QListWidget#dialogNav::item:hover {
    background-color: @surfaceAlt@;
    color: @textPrimary@;
}
QListWidget#dialogNav::item:selected {
    background-color: @accentTint@;
    color: @textPrimary@;
    font-weight: 600;
}
QLabel#statusBadge {
    border-radius: 10px;
    padding: 3px 10px;
    font-weight: 600;
    background-color: @neutralTint@;
    color: @textSecondary@;
}
QLabel#statusBadge[tone="accent"] {
    background-color: @accentTint@;
    color: @accentText@;
}
QLabel#statusBadge[tone="success"] {
    background-color: @successTint@;
    color: @successText@;
}
QLabel#statusBadge[tone="warning"] {
    background-color: @warningTint@;
    color: @warningText@;
}
QLabel#statusBadge[tone="danger"] {
    background-color: @dangerTint@;
    color: @dangerText@;
}
/* Home page lists (core/homepage.cpp): recent projects and gallery entries
   are rows, not framed buttons. */
QPushButton#homeLink {
    border: none;
    background: transparent;
    text-align: left;
    padding: 6px 8px;
    border-radius: @radiusControl@px;
    color: @textPrimary@;
}
QPushButton#homeLink:hover {
    background-color: @hoverFill@;
}
/* Home page header: a card with the brand and three number tiles. */
QFrame#homeHero {
    background-color: @surface@;
    border: 1px solid @border@;
    border-radius: @radiusCard@px;
}
QFrame#homeHero .QWidget {
    background-color: @surface@;
}
QFrame#homeTile {
    background-color: @accentTint@;
    border: none;
    border-radius: @radiusCard@px;
}
QLabel#homeTileValue {
    color: @accentText@;
    background: transparent;
}
QLabel#homeTileValue[tone="success"] {
    color: @successText@;
}
/* Workspace shortcuts under the dashboard picture. */
QPushButton#homeChip {
    background-color: @surfaceAlt@;
    border: 1px solid @border@;
    border-radius: @radiusControl@px;
    padding: 6px 12px;
    text-align: left;
    color: @textPrimary@;
}
QPushButton#homeChip:hover {
    border-color: @accent@;
}
/* Robots: a hover-lit row with a round avatar tinted by state. */
QFrame#homeRobotRow {
    background-color: transparent;
}
/* Gallery: a clickable card per dashboard; the open one has an accent border. */
QFrame#homeGalleryCard {
    background-color: @surfaceAlt@;
    border: 1px solid @border@;
    border-radius: @radiusCard@px;
}
QFrame#homeGalleryCard:hover,
QFrame#homeGalleryCard:focus {
    border-color: @accent@;
}
QFrame#homeGalleryCard[current="true"] {
    border-color: @accent@;
    background-color: @accentTint@;
}
QToolButton#homeGalleryMenu {
    border: none;
    background: transparent;
    border-radius: @radiusControl@px;
    padding: 4px;
}
QToolButton#homeGalleryMenu:hover {
    background-color: @pressedFill@;
}
QToolButton#homeGalleryMenu::menu-indicator {
    image: none;
}
QLabel#homeAvatar {
    border-radius: 16px;
    background-color: @neutralTint@;
}
QLabel#homeAvatar[tone="accent"] {
    background-color: @accentTint@;
}
QLabel#homeAvatar[tone="success"] {
    background-color: @successTint@;
}
QLabel#homeAvatar[tone="warning"] {
    background-color: @warningTint@;
}
QLabel#homeProjectIcon {
    border-radius: @radiusCard@px;
    background-color: @accentTint@;
}
QFrame#dialogCard {
    background-color: @surface@;
    border: 1px solid @border@;
    border-radius: @radiusCard@px;
}
/* Plain containers inside a card take the card's fill instead of the
   generic QWidget background (".QWidget" = that exact class only). */
QFrame#dialogCard .QWidget {
    background-color: @surface@;
}
)";

    // Translucent tints for the selected side-list row and the badges.
    // Before the plain tokens: "@accentTint@" must not be eaten as "@accent@".
    const auto tint = [](QColor c) {
        c.setAlphaF(0.16);
        return cssColor(c);
    };
    // The bases a badge or a colored number can sit on.
    const auto text = [&p](const QColor& c) {
        constexpr double kTint = 0.16;
        return cssColor(readableOn(c, {mixColors(c, p.background, kTint),
                                       mixColors(c, p.surface, kTint),
                                       mixColors(c, p.surfaceAlt, kTint)}));
    };
    // Filled buttons: hover and press step away from the label's color.
    const auto step = [&p](const QColor& fill, double amount) {
        const QColor label = textOnFill(fill, p);
        const bool lightLabel = contrastRatio(label, Qt::black) > contrastRatio(label, Qt::white);
        return cssColor(mixColors(lightLabel ? Qt::black : Qt::white, fill, amount));
    };
    const auto variantStates = [&step](const char* variant, const QColor& fill) {
        return QStringLiteral(
                   "QPushButton[variant=\"%1\"]:hover { background-color: %2; border-color: %2; }\n"
                   "QPushButton[variant=\"%1\"]:pressed { background-color: %3; border-color: %3; }\n"
                   "QPushButton[variant=\"%1\"]:focus { border-color: @textPrimary@; }\n")
            .arg(QLatin1String(variant), step(fill, kHoverStep), step(fill, kPressedStep));
    };
    qss.replace("@variantStates@",
                variantStates("primary", p.accent) + variantStates("success", p.success) +
                    variantStates("warning", p.warning) + variantStates("danger", p.danger));
    const auto wash = [&p](double alpha) {
        QColor c = p.textPrimary;
        c.setAlphaF(alpha);
        return cssColor(c);
    };
    qss.replace("@hoverFill@", wash(kHoverWash));
    qss.replace("@pressedFill@", wash(kPressedWash));
    qss.replace("@buttonHover@", cssColor(mixColors(p.textPrimary, p.surface, kHoverWash)));
    qss.replace("@buttonPressed@", cssColor(mixColors(p.textPrimary, p.surface, kPressedWash)));
    qss.replace("@controlBorder@",
                cssColor(mixColors(p.textSecondary, p.surface, kControlBorderStrength)));
    qss.replace("@radiusControl@", QString::number(kRadiusControl));
    qss.replace("@radiusCard@", QString::number(kRadiusCard));
    qss.replace("@accentText@", text(p.accent));
    qss.replace("@successText@", text(p.success));
    qss.replace("@warningText@", text(p.warning));
    qss.replace("@dangerText@", text(p.danger));
    qss.replace("@onAccent@", cssColor(textOnFill(p.accent, p)));
    qss.replace("@onSuccess@", cssColor(textOnFill(p.success, p)));
    qss.replace("@onWarning@", cssColor(textOnFill(p.warning, p)));
    qss.replace("@onDanger@", cssColor(textOnFill(p.danger, p)));
    qss.replace("@accentTint@", tint(p.accent));
    qss.replace("@successTint@", tint(p.success));
    qss.replace("@warningTint@", tint(p.warning));
    qss.replace("@dangerTint@", tint(p.danger));
    qss.replace("@neutralTint@", tint(p.textSecondary));
    qss.replace("@navCompactPad@", QString::number(kNavCompactItemPadding));
    qss.replace("@background@", cssColor(p.background));
    qss.replace("@surfaceAlt@", cssColor(p.surfaceAlt));
    qss.replace("@surface@", cssColor(p.surface));
    qss.replace("@borderStrong@", cssColor(p.borderStrong));
    qss.replace("@border@", cssColor(p.border));
    qss.replace("@textPrimary@", cssColor(p.textPrimary));
    qss.replace("@textSecondary@", cssColor(p.textSecondary));
    qss.replace("@textDisabled@", cssColor(p.textDisabled));
    qss.replace("@accentHover@", cssColor(p.accentHover));
    qss.replace("@accentPressed@", cssColor(p.accentPressed));
    qss.replace("@accent@", cssColor(p.accent));
    qss.replace("@success@", cssColor(p.success));
    qss.replace("@warning@", cssColor(p.warning));
    qss.replace("@danger@", cssColor(p.danger));
    qss.replace("@comboArrowUri@", arrowImagePath(p.textSecondary, "combo", /*pointingDown=*/true));
    qss.replace("@spinUpArrowUri@",
                arrowImagePath(p.textSecondary, "spin_up", /*pointingDown=*/false));
    qss.replace("@checkArrowUri@", checkImagePath(textOnFill(p.accent, p)));

    return qss;
}

}  // namespace traceview
