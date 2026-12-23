#pragma once

#include <QPlainTextEdit>
#include <QStringDecoder>
#include <QTextCharFormat>
#include <QTimer>
#include <QVector>

namespace traceview {

struct ThemePalette;

// Dumb terminal over BTP TERMINAL_IN/OUT. No input line, local echo or
// prompt: the dongle's ShellSerial is the line editor. This widget only
// (a) forwards raw keystrokes while focused (Ctrl+Shift+C/V, and Ctrl+C with
// a selection, are the clipboard exceptions) and
// (b) render whatever comes back in appendData() using the same tiny
// line model ShellSerial's output already assumes: \r returns to column 0
// (without erasing), \b moves the cursor left one column, \n commits the
// current line to scrollback, and any other byte >=0x20 overwrites (or
// extends) the line at the current column.
// Nothing here talks to SerialManager/BtpSession directly; SerialWidgetBridge
// wires sendRequested()/appendData() to the BTP terminal channel.
//
// ANSI: appendData() renders the SGR subset TinyShell may send (ESC [ ... m:
// 0/1/2/3/22/23/30/31/32/33/34/36/39/90) and ESC [ K, mapping colours to
// ThemePalette tokens so a theme switch re-tints. Other CSI sequences are
// swallowed.
class SerialTerminalWidget : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit SerialTerminalWidget(QWidget* parent = nullptr);

public slots:
    // Entry point for a TERMINAL_OUT frame's payload bytes.
    void appendData(const QByteArray& data);

    // Wipes the log and the in-progress line state.
    void clearTerminal();

    // Layout mode owns the mouse for arranging cells, so it can hide this
    // operational cursor until the dashboard returns to Run mode.
    void setCursorBlinkEnabled(bool enabled);

signals:
    // TERMINAL_IN bytes per keystroke: Backspace 0x7f, Enter '\r', Tab '\t',
    // arrows ESC [ A/B/C/D, Ctrl+<letter> its control code. Ctrl+Shift+V
    // sends the clipboard in one go.
    void sendRequested(const QByteArray& data);

    // Ctrl+Left / Ctrl+Right while this terminal has focus. Emitted instead
    // of forwarding anything to the dongle (the bare arrow keys still go out
    // as ESC [ D / ESC [ C) -- SerialMonitorWidget connects these to cycling
    // its sibling per-device tabs.
    void previousTabRequested();
    void nextTabRequested();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

    // Soft keyboard (Android/iOS). setReadOnly(true) clears
    // WA_InputMethodEnabled, so the platform never raises the keyboard on tap;
    // these re-enable it and forward the IME's committed text to the dongle
    // (a soft keyboard delivers typed text as QInputMethodEvent, not keys).
    void mouseReleaseEvent(QMouseEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

    // Keeps Tab as terminal input: read-only, QPlainTextEdit would let Qt
    // move focus on Tab before keyPressEvent() runs.
    bool focusNextPrevChild(bool next) override;

private:
    static constexpr int kCursorBlinkIntervalMs = 600;
    // A device that never sends a line break (binary data, a wrong baud rate)
    // gets one here: the whole line is redrawn on every chunk, and the
    // scrollback limit only counts finished lines.
    static constexpr int kMaxLineLength = 4096;

    // The active graphic rendition, carried across appendData() calls and
    // across committed lines exactly as a real terminal carries SGR state.
    // `role` indexes the ANSI-colour -> ThemePalette-token table in the .cpp
    // (0 == default foreground); the flags are bold / faint / italic.
    struct Pen {
        quint8 role = 0;
        bool bold = false;
        bool faint = false;
        bool italic = false;
        bool operator==(const Pen& o) const {
            return role == o.role && bold == o.bold && faint == o.faint && italic == o.italic;
        }
        bool operator!=(const Pen& o) const { return !(*this == o); }
    };
    enum class EscState { Normal, Esc, Csi };

    void putChar(QChar c);
    void commitLine();
    void renderCurrentLineAndCursor();
    void renderCurrentLine();  // the current line into the document
    // The widget's caret at m_cursorCol, unless that would disturb what the
    // user is looking at: a selection, or a view that does not follow output.
    void placeCaret();
    // Typed or pasted bytes to the device. Ends a selection, as terminals do,
    // so a forgotten one never turns a later Ctrl+C into a copy.
    void sendInput(const QByteArray& data);
    void clearSelection();
    void insertLineRuns(QTextCursor& cursor, const QString& line, const QVector<Pen>& pens);
    QTextCharFormat charFormatForPen(const Pen& pen) const;
    void applySgr(const QString& params);
    void eraseInLine(int mode);
    void retintScrollback();
    QRect terminalCursorRect() const;
    void updateCursorOverlay();
    void resetCursorBlink();
    void toggleCursorBlink();
    void applyPreferences();

    QString m_currentLine;
    QVector<Pen> m_linePens;  // one per QChar of m_currentLine (short entries -> default Pen)
    int m_cursorCol = 0;
    Pen m_pen;
    EscState m_escState = EscState::Normal;
    QString m_csiParams;
    QStringDecoder m_utf8Decoder{QStringConverter::Utf8};
    QTimer m_cursorBlinkTimer;
    QWidget* m_cursorOverlay = nullptr;
    bool m_cursorBlinkEnabled = true;
    bool m_cursorVisible = false;
    bool m_autoScroll = true;
};

}  // namespace traceview
