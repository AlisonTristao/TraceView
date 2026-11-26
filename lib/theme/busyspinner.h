#pragma once

#include <QWidget>

class QTimer;

namespace traceview {

// Indeterminate spinner in the parent's top-right corner (follows resizes
// via an event filter) while a background load runs. start()/stop() only.
class BusySpinner : public QWidget {
    Q_OBJECT

public:
    explicit BusySpinner(QWidget* parent);

    // Shows the spinner and starts animating. Safe to call again while
    // already running.
    void start();
    // Hides the spinner and stops the repaint timer, so an idle spinner
    // costs nothing.
    void stop();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void reposition();

    QTimer* m_timer;
    int m_angle = 0;
};

}  // namespace traceview
