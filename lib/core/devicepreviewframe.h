#pragma once

#include <QRect>
#include <QSize>
#include <QWidget>

class QResizeEvent;
class QPaintEvent;

namespace traceview {

// Small/Medium preview viewports: rough portrait phone/tablet sizes, not a
// real device. Clamped to the room available (layoutContent()).
const QSize kSmallViewportSize(360, 700);
// A real Android tablet's portrait size (800x1280 dp). Must stay wider than
// kSmallBreakpointMaxViewportWidth + kBreakpointHysteresisPx
// (mainwindow_p.h) so the width previewed as Medium is also the width a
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

    // QSize() means no frame (Large): the content fills rect(). A valid size
    // shows a device screen of that size, clamped to the room available and
    // always whole; taller content scrolls inside it.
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
