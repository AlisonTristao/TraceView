#pragma once

#include <QRect>
#include <QSize>
#include <QWidget>

class QResizeEvent;
class QPaintEvent;

namespace traceview {

// Device viewport sizes for a manual Small/Medium preview (see
// MainWindow::applyBreakpointViewport()) -- rough portrait phone/tablet
// proportions, not any specific real device. Starting defaults, not
// validated against real hardware yet. BOTH dimensions are clamped to
// whatever room this frame actually has (see DevicePreviewFrame::
// layoutContent()) -- a phone's screen is always shown whole, the way a
// real phone's screen is, rather than spilling off a smaller monitor or
// growing a scrollbar of its own; content that needs more room than the
// device's own screen scrolls INSIDE it instead (see MainWindow::
// applyBreakpointViewport()'s canvas-height-multiplier handling, which now
// grows m_dashboardGrid's own minimumHeight rather than this frame's).
const QSize kSmallViewportSize(360, 700);
// A real Android tablet's portrait size (800x1280 dp). Must stay wider than
// kSmallBreakpointMaxViewportWidth + kBreakpointHysteresisPx
// (mainwindow.cpp) so the width previewed as Medium is also the width a
// real device auto-detects as Medium -- the earlier 600x1000 fell inside
// Small's range, so a portrait tablet got the Small layout instead.
const QSize kMediumViewportSize(800, 1280);

// Frames the whole app (MainWindow's m_appShell) in a phone/tablet-sized
// viewport for the Small/Medium preview, with the same compact chrome
// Android gets. Positions it in resizeEvent(), no QLayout. MainWindow's
// central widget; see docs/DASHBOARD.md "Screen-size breakpoints".
class DevicePreviewFrame : public QWidget {
    Q_OBJECT

public:
    explicit DevicePreviewFrame(QWidget* parent = nullptr);

    // Reparents `widget` as this frame's sole content. Ownership follows the
    // reparenting, same as QScrollArea::setWidget() -- this frame is now
    // responsible for it.
    void setContentWidget(QWidget* widget);

    // QSize() (invalid, the default) means "no frame": the content widget
    // fills the frame's whole rect(), pixel for pixel -- Large. A valid
    // size requests that device's own viewport (Small/Medium); BOTH its
    // width and height are clamped to whatever room this frame actually has
    // (see resizeEvent()/layoutContent()) -- the device's screen is always
    // shown whole, like a real phone's screen, never taller or wider than
    // what's actually on screen. Content that needs more room than that
    // scrolls inside the device instead (MainWindow's own dashboard scroll
    // area, now nested inside m_appShell -- see MainWindow::MainWindow()).
    void setDeviceSize(QSize size);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;
    // Dims the frame's own area outside the device rect and outlines the
    // device with a 1px bezel -- a no-op when there's no frame (Large),
    // since the content widget already covers the entire rect() in that
    // case and there's nothing left to draw around.
    void paintEvent(QPaintEvent* event) override;

private:
    // Recomputes m_deviceRect from the current m_deviceSize/geometry and
    // applies it to m_content -- called from setContentWidget(),
    // setDeviceSize(), and resizeEvent() alike, so all three stay in sync
    // through one place.
    void layoutContent();

    QWidget* m_content = nullptr;
    QSize m_deviceSize;  // invalid QSize() = no frame (Large)
    // The device's rect in this frame's own coordinates, last computed by
    // layoutContent() -- empty/invalid whenever m_deviceSize is. paintEvent()
    // reads this to know what to leave alone versus dim.
    QRect m_deviceRect;
};

}  // namespace traceview
