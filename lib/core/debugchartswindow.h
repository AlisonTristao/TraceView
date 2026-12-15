#pragma once

#include <QDialog>
#include <QElapsedTimer>

class QTimer;

namespace traceview {

class AudioAnalyzerWidget;
class DummyLineChartWidget;
class DummyBarChartWidget;
class DummyGaugeWidget;
class SerialMonitorWidget;

// Developer-only window (Debug menu): one of each widget type (the chat
// left out) in real DashboardCells, fed synthetic data, to check rendering,
// fonts and themes without a device or project. Non-modal, so the feed
// keeps ticking.
class DebugChartsWindow : public QDialog {
    Q_OBJECT

public:
    explicit DebugChartsWindow(QWidget* parent = nullptr);

private:
    void tick();
    // Feeds the audio widgets a synthetic stream, paced by m_audioClock.
    void tickAudio();
    void updateFpsTitle();
    // Feeds data as fast as the event loop allows instead of every 50 ms,
    // so only the charts' own repaint throttle limits them.
    void setStressMode(bool enabled);

    qint64 m_tick = 0;
    quint64 m_lastFrameCount = 0;
    QTimer* m_tickTimer = nullptr;
    DummyLineChartWidget* m_lineChart = nullptr;
    DummyBarChartWidget* m_barChart = nullptr;
    DummyGaugeWidget* m_gauge = nullptr;
    SerialMonitorWidget* m_serialMonitor = nullptr;
    // One Audio Analyzer per view, spectrum and spectrogram.
    AudioAnalyzerWidget* m_audioSpectrum = nullptr;
    AudioAnalyzerWidget* m_audioSpectrogram = nullptr;
    QElapsedTimer m_audioClock;
    qint64 m_audioSamples = 0;
    quint32 m_audioSeq = 0;
    double m_chirpPhase = 0.0;
};

}  // namespace traceview
