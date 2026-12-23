#pragma once

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QElapsedTimer>
#include <QMargins>
#include <QPointer>
#include <QVariantAnimation>
#include <functional>

#include "backend/controlcommand.h"
#include "dashboard/dashboardwidget.h"
#include "dashboard/telemetryconsumer.h"
#include "dashboard/widgets/controldata.h"
#include "dashboard/widgets/controlstyle.h"

class QDialog;
class QTimer;
class QHBoxLayout;
class QVBoxLayout;

namespace traceview {

// The control widgets: push button, toggle switch, slider and LED. Each one
// paints itself through the control paint building blocks
// (controlpainting.h) in the look its ControlStyle (controlstyle.h) picks --
// the app-wide one from View > Control Style, or the control's own "style"
// config. docs/CONTROL_STYLE.md is the manual.

// What every control kind shares: no cell header (the header would eat a
// disproportionate share of an already-small cell), the edit-mode panel
// fill, and the style -- resolved from the control's own choice and the
// app-wide setting, and re-resolved whenever either the setting or the
// palette changes. A subclass pushes the resolved style to its parts in
// applyControlStyle(), and calls refreshControlStyle() once at the end of
// its constructor.
class StyledControlWidget : public DashboardWidget {
public:
    explicit StyledControlWidget(QWidget* parent = nullptr);
    ~StyledControlWidget() override;

    bool wantsCellHeader() const override {
        return false;
    }
    void setEditModeHint(bool editMode) override;

    const ControlStyle& controlStyle() const {
        return m_style;
    }
    const ControlColors& controlColors() const {
        return m_colors;
    }

    // The margin between the cell edge and the control's content: none
    // without a plate -- the grid's gutter is the only space between two
    // widgets -- and a fixed one inside a plate (Panel), so the screws have
    // room. Never depends on edit/Run mode, so nothing moves between them.
    // See "Spacing" in docs/LAYOUT.md.
    QMargins contentMargins() const;

    // Also withdraws an open question.
    void aboutToBeRemoved() override {
        withdrawQuestion();
    }

protected:
    // Asks `text` without blocking and runs `accepted` on Yes. One question
    // at a time: a second one while it is open is ignored.
    void askFirst(const QString& title, const QString& text, std::function<void()> accepted);
    // Closes an open question as if the answer were No.
    void withdrawQuestion();
    void hideEvent(QHideEvent* event) override;

    // The styled background, then the style's screws (Panel) over it --
    // under the control itself, which keeps clear of the corners.
    void paintEvent(QPaintEvent* event) override;

    // Reads the "style" key of a control config; refreshes when it changed.
    void setStyleChoice(const QJsonObject& config);
    void refreshControlStyle();
    virtual void applyControlStyle() {}
    void bareCardChanged() override {
        updatePanelFill();
    }

private:
    // The surface "plate" behind the control: shown while arranging, and
    // always in a style with screws (Panel) -- screws need a plate to sit in.
    void updatePanelFill();

    QPointer<QDialog> m_question;
    ControlStyleChoice m_choice;
    bool m_editMode = false;
    ControlStyle m_style;
    ControlColors m_colors;
};

// A line of text in a control's look: a title above the control (Title) or
// the state text beside it (State). Painted rather than a QLabel so the
// app stylesheet's label rules can't override the style's font and color.
class ControlText : public QWidget {
public:
    enum class Role { Title, State };

    explicit ControlText(Role role, QWidget* parent = nullptr);

    void setText(const QString& text);
    QString text() const {
        return m_text;
    }
    void setLook(const ControlStyle& style, const ControlColors& colors);
    // Left (default) or centered.
    void setAlignment(Qt::Alignment alignment);
    // The width `text` takes in this role's font -- to reserve room for the
    // longest of several texts so swapping them doesn't move anything.
    int textWidth(const QString& text) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QFont roleFont() const;
    QString shownText() const;
    QString shownText(const QString& text) const;

    Role m_role;
    Qt::Alignment m_alignment = Qt::AlignLeft;
    QString m_text;
    ControlStyle m_style;
    ControlColors m_colors;
};

// The push button itself, painted by paintControlButton(). A
// QAbstractButton, so pressed()/released()/clicked() and keyboard activation
// work as with QPushButton.
class ControlButton : public QAbstractButton {
public:
    explicit ControlButton(QWidget* parent = nullptr);

    void setLook(const ControlStyle& style, const ControlColors& colors, ControlTone tone);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;

private:
    ControlStyle m_style;
    ControlColors m_colors;
    ControlTone m_tone = ControlTone::Accent;
};

// A momentary button (no state). Uses pressed()/released(), not clicked(),
// since Momentary and long press need both. Commands go out on
// sendRequested(); SerialWidgetBridge forwards them to the device. A press
// always gets its release: also when the button is hidden, disabled,
// reconfigured or removed while held.
class PushButtonWidget : public StyledControlWidget {
    Q_OBJECT

public:
    explicit PushButtonWidget(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    void aboutToBeRemoved() override;

signals:
    // A fully-formed outbound command (SerialWidgetBridge sends it).
    void sendRequested(const QByteArray& command, traceview::ControlCommandKind kind);

protected:
    void applyControlStyle() override;
    void resizeEvent(QResizeEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void onButtonPressed();
    // Ends an accepted press, once: stops the timers and sends the release.
    void finishPress();
    // confirmBeforeSend: asks, then sends the click's commands together.
    void onButtonClicked();
    void sendCommand(const QString& text, ControlCommandKind kind);

    ControlButton* m_button = nullptr;
    PushButtonCommandConfig m_config;
    QTimer* m_repeatTimer = nullptr;
    QTimer* m_longPressTimer = nullptr;
    QElapsedTimer m_debounceElapsed;
    bool m_debounceValid = false;
    bool m_pressActive = false;
    QElapsedTimer m_heldElapsed;  // confirmBeforeSend: how long it was held
};

// The switch itself, painted by paintControlSwitch() at the natural size
// its look asks for (controlSwitchSize()). It slides between states over
// ~150ms when the user flips it; setChecked() with signals blocked (a config
// load) lands instantly instead.
class ToggleSwitch : public QAbstractButton {
    Q_OBJECT

public:
    explicit ToggleSwitch(QWidget* parent = nullptr);

    void setLook(const ControlStyle& style, const ControlColors& colors, const QString& offText,
                 const QString& onText);
    QSize sizeHint() const override;

    // A click then only emits flipRequested() and the position stays.
    void setAskBeforeFlip(bool ask) {
        m_askBeforeFlip = ask;
    }
    // Shows a position at once, without toggled().
    void showPosition(bool checked);

signals:
    void flipRequested(bool checked);

protected:
    void paintEvent(QPaintEvent* event) override;
    void nextCheckState() override;

private:
    void onToggled(bool checked);

    bool m_askBeforeFlip = false;

    // 0 (off) .. 1 (on) slide progress, only read while running.
    QVariantAnimation m_slideAnim;
    ControlStyle m_style;
    ControlColors m_colors;
    QString m_offText;
    QString m_onText;
};

// An on/off switch. `defaultState` applies on the first config only, so an
// edit does not flip it back. sendRequested() fires when the user changes it.
class ControlLeader;

class ToggleSwitchWidget : public StyledControlWidget {
    Q_OBJECT

public:
    explicit ToggleSwitchWidget(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    // The position, once the user has flipped it.
    QVariant runtimeState() const override;
    void restoreRuntimeState(const QVariant& state) override;
    // The command behind the last flip was refused: shows the old position
    // again, since the robot is still in it.
    void revertFlip();

signals:
    void toggled(bool checked);
    void sendRequested(const QByteArray& command, traceview::ControlCommandKind kind);

protected:
    void applyControlStyle() override;

private:
    void updateStateText();

    QVBoxLayout* m_layout = nullptr;
    QHBoxLayout* m_row = nullptr;
    ControlText* m_title = nullptr;
    ToggleSwitch* m_switch = nullptr;
    ControlLeader* m_leader = nullptr;
    ControlText* m_state = nullptr;
    // The checkbox look: the title moves into the row, after the box, as on
    // a printed form.
    bool m_formRow = false;
    ToggleCommandConfig m_config;
    bool m_configInitialized = false;
    bool m_touched = false;
};

// The slider itself, painted by paintControlSlider(). A QAbstractSlider, so
// range, value, keyboard stepping and sliderReleased() behave as QSlider's.
class ControlSlider : public QAbstractSlider {
public:
    explicit ControlSlider(QWidget* parent = nullptr);

    // `scaleLabels`: min, middle and max, printed by looks with a scale.
    void setLook(const ControlStyle& style, const ControlColors& colors,
                 const QStringList& scaleLabels);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    // Left to the page, which scrolls: turning the wheel over a slider must
    // not move a robot.
    void wheelEvent(QWheelEvent* event) override;

private:
    int valueAt(qreal x) const;

    ControlStyle m_style;
    ControlColors m_colors;
    QStringList m_scaleLabels;
};

// The value box beside a slider, painted by paintControlReadout(). Sized
// for the widest text it will show so it doesn't jump while dragging.
class ControlReadout : public QWidget {
public:
    explicit ControlReadout(QWidget* parent = nullptr);

    void setText(const QString& text);
    void setWidestText(const QString& text);
    void setLook(const ControlStyle& style, const ControlColors& colors);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString m_text;
    QString m_widest;
    ControlStyle m_style;
    ControlColors m_colors;
};

// A slider over double min/max/step (mapped by controldata.h).
// `defaultValue` applies on the first config only. Sends `commandTemplate`
// with {value} while dragging (every `throttleMs`) or on release. Keyboard
// steps have no release: they count as one once the keys rest.
class SliderWidget : public StyledControlWidget {
    Q_OBJECT

public:
    explicit SliderWidget(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    void aboutToBeRemoved() override;
    // The value (not the tick), once the user has moved it.
    QVariant runtimeState() const override;
    void restoreRuntimeState(const QVariant& state) override;

signals:
    void valueChanged(int value);
    void sendRequested(const QByteArray& command, traceview::ControlCommandKind kind);

protected:
    void applyControlStyle() override;
    void hideEvent(QHideEvent* event) override;

private:
    void onSliderValueChanged(int index);
    void onSliderReleased();
    // Sends what a pause of the keyboard or the throttle still holds back.
    void flushPending();
    void updateValueLabel(double value);
    void scheduleContinuousSend(double value);
    void sendCommandFor(double value, ControlCommandKind kind);
    QString formatValue(double value) const;

    QVBoxLayout* m_layout = nullptr;
    ControlText* m_title = nullptr;
    ControlSlider* m_slider = nullptr;
    ControlReadout* m_readout = nullptr;
    SliderCommandConfig m_config;
    bool m_configInitialized = false;
    bool m_touched = false;
    QTimer* m_settleTimer = nullptr;  // restarted by every keyboard step
    bool m_throttleActive = false;
    bool m_hasPendingSend = false;
    double m_pendingValue = 0.0;
};

// The LED lamp, painted by paintControlLed() as large as the space it gets
// allows (up to a cap, so a big cell doesn't get a dinner plate).
class LedLamp : public QWidget {
public:
    explicit LedLamp(QWidget* parent = nullptr);

    void setLook(const ControlStyle& style, const ControlColors& colors);
    void setLit(bool lit, const QColor& color);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ControlStyle m_style;
    ControlColors m_colors;
    QColor m_color;
    bool m_lit = false;
};

// An indicator lamp bound to one telemetry field (LedConfig,
// controldata.h): lit while the field's value meets the configured
// condition, or showing the field as a 0xRRGGBB color. It reads its field
// as a TelemetryConsumer (telemetryconsumer.h), so MainWindow subscribes its
// topic like any other bound widget's.
class LedWidget : public StyledControlWidget, public TelemetryConsumer {
    Q_OBJECT

public:
    explicit LedWidget(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    void deviceConnectionChanged(bool connected) override;

    // Whether the lamp is lit now (ignoring the blink phase) -- exposed for
    // tests.
    bool isOn() const {
        return m_on;
    }
    QColor currentColor() const;

    QVector<TelemetryTopicRequest> topicRequests() const override;
    void onFieldSample(const TelemetryFieldBinding& binding, quint64 timestampUs,
                       double value) override;
    void onArraySample(const TelemetryFieldBinding& binding, quint64 timestampUs,
                       const QVector<float>& values) override;
    void onTextSample(quint32 sourceId, quint16 topicId, quint64 timestampUs,
                      const QString& text) override;

protected:
    void applyControlStyle() override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void setValue(double value);
    void updateLamp();
    void fitLamp();

    QVBoxLayout* m_layout = nullptr;

    LedConfig m_config;
    QString m_deviceId;
    ControlText* m_title = nullptr;
    LedLamp* m_lamp = nullptr;
    ControlText* m_state = nullptr;
    QTimer* m_blinkTimer = nullptr;
    bool m_hasValue = false;
    double m_value = 0.0;
    bool m_on = false;
    bool m_blinkPhase = true;
};

}  // namespace traceview
