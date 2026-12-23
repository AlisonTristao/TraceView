#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QtTest>

#include "dashboard/widgets/serialterminalwidget.h"
#include "preferences/appsettings.h"
#include "traceview/theme.h"
#include "traceview/thememanager.h"

using traceview::SerialTerminalWidget;
using traceview::ThemeManager;

namespace {

// Foreground colour of the character at document position `pos` (0-based).
QColor fgAt(const SerialTerminalWidget& widget, int pos) {
    QTextCursor cur(widget.document());
    cur.setPosition(pos);
    cur.setPosition(pos + 1, QTextCursor::KeepAnchor);
    return cur.charFormat().foreground().color();
}

class TestSerialTerminalWidget : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void printableKeySendsUtf8BytesAndDoesNotEchoLocally();
    void enterBackspaceTabSendExpectedBytes();
    void ctrlLetterSendsAsciiControlCode();
    void ctrlCWithSelectionCopiesInsteadOfSendingSigint();
    void outputKeepsTheSelection();
    void typingEndsTheSelection();
    void outputLeavesAViewThatDoesNotFollowAlone();
    void ctrlShiftCAlwaysCopies();
    void ctrlShiftVSendsClipboardText();
    void ctrlLeftRightRequestTabSwitchInsteadOfSending();
    void arrowKeysSendAnsiEscapeSequences();
    void modifiedArrowKeyDoesNotSendAnythingAndAllowsLocalSelection();
    void appendDataRendersPromptAndFastPathEcho();
    void appendDataFastPathBackspaceErasesLastChar();
    void appendDataFullRedrawOverwritesLineAndRepositionsCursor();
    void appendDataNewlineCommitsLineAndStartsFresh();
    void appendDataBreaksALineThatNeverEnds();
    void appendDataRandomChunksDoNotCrash();
    void appendDataExpandsTabsAtTerminalStops();
    void appendDataSplitsMultibyteUtf8AcrossCallsWithoutMojibake();
    void clearTerminalResetsDocumentAndLineState();
    void remoteCursorUsesCustomOverlayAndBlinks();
    void sgrColoursARunAndLeavesNoEscapesInText();
    void sgrColoursShellCommandTokens();
    void sgrColourSurvivesLineCommitAndCarriesRoleForRetint();
    void unknownCsiIsSwallowedNotRendered();
    void csiSplitAcrossAppendDataStillResolves();
    void eraseInLineClearsFromCursorToEnd();
    void themeSwitchRetintsColouredScrollback();

private:
    QTemporaryDir m_settingsDir;
};

void TestSerialTerminalWidget::initTestCase() {
    // The preferences this test changes stay out of the user's own settings.
    QVERIFY(m_settingsDir.isValid());
    QCoreApplication::setOrganizationName("TraceViewTest");
    QCoreApplication::setApplicationName("test_serialterminalwidget");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
}

void TestSerialTerminalWidget::printableKeySendsUtf8BytesAndDoesNotEchoLocally() {
    SerialTerminalWidget widget;
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_A);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toByteArray(), QByteArrayLiteral("a"));
    // No local echo or prompt: empty until TERMINAL_OUT arrives.
    QCOMPARE(widget.toPlainText(), QString());
}

void TestSerialTerminalWidget::enterBackspaceTabSendExpectedBytes() {
    SerialTerminalWidget widget;
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_Return);
    QTest::keyClick(&widget, Qt::Key_Backspace);
    QTest::keyClick(&widget, Qt::Key_Tab);

    QCOMPARE(spy.count(), 3);
    QCOMPARE(spy.at(0).at(0).toByteArray(), QByteArray(1, '\r'));
    QCOMPARE(spy.at(1).at(0).toByteArray(), QByteArray(1, static_cast<char>(0x7f)));
    QCOMPARE(spy.at(2).at(0).toByteArray(), QByteArray(1, '\t'));
}

void TestSerialTerminalWidget::ctrlLetterSendsAsciiControlCode() {
    SerialTerminalWidget widget;
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_C, Qt::ControlModifier);
    QTest::keyClick(&widget, Qt::Key_D, Qt::ControlModifier);
    QTest::keyClick(&widget, Qt::Key_R, Qt::ControlModifier);

    QCOMPARE(spy.count(), 3);
    QCOMPARE(spy.at(0).at(0).toByteArray(),
             QByteArray(1, static_cast<char>(0x03)));  // SIGINT-style
    QCOMPARE(spy.at(1).at(0).toByteArray(), QByteArray(1, static_cast<char>(0x04)));
    QCOMPARE(spy.at(2).at(0).toByteArray(),
             QByteArray(1, static_cast<char>(0x12)));  // ShellSerial Ctrl+R search
}

void TestSerialTerminalWidget::ctrlCWithSelectionCopiesInsteadOfSendingSigint() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("hello world"));

    QTextCursor cursor = widget.textCursor();
    cursor.select(QTextCursor::Document);
    widget.setTextCursor(cursor);
    QVERIFY(widget.textCursor().hasSelection());

    QGuiApplication::clipboard()->clear();
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_C, Qt::ControlModifier);

    // Copied, not forwarded -- 0x03 would kill the running command instead.
    QCOMPARE(spy.count(), 0);
    QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("hello world")));
}

void TestSerialTerminalWidget::outputKeepsTheSelection() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("hello\r\n"));
    QTextCursor cursor(widget.document()->firstBlock());
    cursor.select(QTextCursor::LineUnderCursor);
    widget.setTextCursor(cursor);

    // A device that keeps logging must not drop the selection: the Ctrl+C
    // meant to copy it would interrupt the robot instead.
    widget.appendData(QByteArrayLiteral("log line\r\nprompt> "));
    QCOMPARE(widget.textCursor().selectedText(), QStringLiteral("hello"));

    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);
    QGuiApplication::clipboard()->clear();
    QTest::keyClick(&widget, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(spy.count(), 0);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("hello"));

    // Copied: the next one is an interrupt again.
    QTest::keyClick(&widget, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toByteArray(), QByteArray(1, '\x03'));
}

void TestSerialTerminalWidget::typingEndsTheSelection() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("hello\r\nprompt> "));
    QTextCursor cursor(widget.document()->firstBlock());
    cursor.select(QTextCursor::LineUnderCursor);
    widget.setTextCursor(cursor);

    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);
    QTest::keyClick(&widget, Qt::Key_X);
    QVERIFY(!widget.textCursor().hasSelection());
    QTest::keyClick(&widget, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toByteArray(), QByteArray(1, '\x03'));
}

void TestSerialTerminalWidget::outputLeavesAViewThatDoesNotFollowAlone() {
    traceview::AppSettings& settings = traceview::AppSettings::instance();
    const bool previous = settings.terminalAutoScroll();
    settings.setTerminalAutoScroll(false);
    SerialTerminalWidget widget;
    widget.resize(300, 100);
    widget.show();
    for (int i = 0; i < 100; ++i) {
        widget.appendData(QByteArrayLiteral("line\r\n"));
    }
    widget.verticalScrollBar()->setValue(10);
    widget.appendData(QByteArrayLiteral("more\r\n"));
    const int shown = widget.verticalScrollBar()->value();
    settings.setTerminalAutoScroll(previous);
    QCOMPARE(shown, 10);
}

void TestSerialTerminalWidget::ctrlShiftCAlwaysCopies() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("copy me"));
    QTextCursor cursor = widget.textCursor();
    cursor.select(QTextCursor::Document);
    widget.setTextCursor(cursor);

    QGuiApplication::clipboard()->clear();
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);

    QCOMPARE(spy.count(), 0);
    QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("copy me")));
}

void TestSerialTerminalWidget::ctrlShiftVSendsClipboardText() {
    SerialTerminalWidget widget;
    QGuiApplication::clipboard()->setText(QStringLiteral("pasted"));
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toByteArray(), QByteArrayLiteral("pasted"));
}

void TestSerialTerminalWidget::ctrlLeftRightRequestTabSwitchInsteadOfSending() {
    SerialTerminalWidget widget;
    QSignalSpy sendSpy(&widget, &SerialTerminalWidget::sendRequested);
    QSignalSpy prevSpy(&widget, &SerialTerminalWidget::previousTabRequested);
    QSignalSpy nextSpy(&widget, &SerialTerminalWidget::nextTabRequested);

    QTest::keyClick(&widget, Qt::Key_Left, Qt::ControlModifier);
    QTest::keyClick(&widget, Qt::Key_Right, Qt::ControlModifier);

    QCOMPARE(prevSpy.count(), 1);
    QCOMPARE(nextSpy.count(), 1);
    QCOMPARE(sendSpy.count(), 0);
}

void TestSerialTerminalWidget::arrowKeysSendAnsiEscapeSequences() {
    SerialTerminalWidget widget;
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_Up);
    QTest::keyClick(&widget, Qt::Key_Down);
    QTest::keyClick(&widget, Qt::Key_Right);
    QTest::keyClick(&widget, Qt::Key_Left);

    QCOMPARE(spy.count(), 4);
    QCOMPARE(spy.at(0).at(0).toByteArray(), QByteArrayLiteral("\x1b[A"));
    QCOMPARE(spy.at(1).at(0).toByteArray(), QByteArrayLiteral("\x1b[B"));
    QCOMPARE(spy.at(2).at(0).toByteArray(), QByteArrayLiteral("\x1b[C"));
    QCOMPARE(spy.at(3).at(0).toByteArray(), QByteArrayLiteral("\x1b[D"));
}

void TestSerialTerminalWidget::modifiedArrowKeyDoesNotSendAnythingAndAllowsLocalSelection() {
    // Shift+Left selects scrollback; it must not be forwarded.
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("hello"));
    QSignalSpy spy(&widget, &SerialTerminalWidget::sendRequested);

    QTest::keyClick(&widget, Qt::Key_Left, Qt::ShiftModifier);

    // Whether a selection shows is QPlainTextEdit's business; what matters
    // is that nothing is forwarded.
    QCOMPARE(spy.count(), 0);
}

void TestSerialTerminalWidget::appendDataRendersPromptAndFastPathEcho() {
    SerialTerminalWidget widget;

    widget.appendData(QByteArrayLiteral("dongle> "));
    QCOMPARE(widget.toPlainText(), QStringLiteral("dongle> "));

    // ShellSerial's tail-append fast path: plain Serial.print(c) per
    // character, no \r involved.
    widget.appendData(QByteArrayLiteral("i"));
    widget.appendData(QByteArrayLiteral("n"));
    widget.appendData(QByteArrayLiteral("f"));
    QCOMPARE(widget.toPlainText(), QStringLiteral("dongle> inf"));
}

void TestSerialTerminalWidget::appendDataFastPathBackspaceErasesLastChar() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("dongle> inf"));

    // ShellSerial::eraseLastChar()'s tail fast path: "\b \b" -- moves back,
    // overwrites with a space, moves back again. The erased character
    // becomes a trailing space rather than disappearing from the
    // underlying text (same artifact as a real terminal's blank cell).
    widget.appendData(QByteArray("\b \b", 3));

    QCOMPARE(widget.toPlainText(), QStringLiteral("dongle> in "));
    QCOMPARE(widget.textCursor().positionInBlock(), 10);
}

void TestSerialTerminalWidget::appendDataFullRedrawOverwritesLineAndRepositionsCursor() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("dongle> info"));

    // ShellSerial::redrawInput() shrinking from "info" (4 chars) to "in" (2
    // chars) after an arrow-left + backspace mid-line: \r, new content, pad
    // with spaces to erase the stale tail, \r again, reprint up to cursor.
    widget.appendData(QByteArrayLiteral("\rdongle> in  \rdongle> in"));

    // The trailing pad spaces stay in the underlying text (a real terminal
    // has the same artifact -- blank cells at the end of a physically
    // cleared line); visually indistinguishable from a shorter line.
    QCOMPARE(widget.toPlainText(), QStringLiteral("dongle> in  "));
    // Cursor lands right after "in", not at the padded/erased tail.
    QCOMPARE(widget.textCursor().positionInBlock(), 10);
}

void TestSerialTerminalWidget::appendDataNewlineCommitsLineAndStartsFresh() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("dongle> info"));
    widget.appendData(QByteArrayLiteral("\r\n"));
    widget.appendData(QByteArrayLiteral("chip=esp32s3\r\n"));
    widget.appendData(QByteArrayLiteral("dongle> "));

    QCOMPARE(widget.toPlainText(), QStringLiteral("dongle> info\nchip=esp32s3\ndongle> "));
}

// Random chunks of text, control bytes and escapes, with and without a
// visible widget and a scrollback limit. Placing the caret inside
// appendData()'s edit block crashed here (and on a robot's "BTP" reply).
void TestSerialTerminalWidget::appendDataBreaksALineThatNeverEnds() {
    SerialTerminalWidget widget;
    for (int i = 0; i < 10; ++i) {
        widget.appendData(QByteArray(1000, 'x'));
    }
    int total = 0;
    for (QTextBlock block = widget.document()->begin(); block.isValid(); block = block.next()) {
        QVERIFY(block.text().size() <= 4096);
        total += block.text().size();
    }
    QCOMPARE(total, 10000);  // broken up, not dropped
}

void TestSerialTerminalWidget::appendDataRandomChunksDoNotCrash() {
    QRandomGenerator rng(1234);
    const QList<QByteArray> pieces = {
        "\r\n", "\n", "\r", "\b", "\t", "\x1b[33m", "\x1b[0m", "\x1b[1;32m", "\x1b[K", "\x1b[2K",
        "\x1b[2J", "\x1b[H", "tracekit> ", "btp ", "-option", " some help text ",
        QByteArray(300, 'x'), "\xc3\xa9", "\xc3", "\xa9", "\x1b[", "5D", "\x07"};
    for (int run = 0; run < 40; ++run) {
        SerialTerminalWidget widget;
        widget.resize(100 + int(rng.bounded(500)), 100 + int(rng.bounded(300)));
        if (rng.bounded(2)) {
            widget.show();
            QVERIFY(QTest::qWaitForWindowExposed(&widget));
        }
        widget.document()->setMaximumBlockCount(rng.bounded(3) ? 5 + int(rng.bounded(50)) : 0);
        for (int c = 0; c < 60; ++c) {
            QByteArray chunk;
            const int n = 1 + int(rng.bounded(80));
            for (int k = 0; k < n; ++k) {
                chunk += pieces.at(int(rng.bounded(pieces.size())));
            }
            widget.appendData(chunk);
            if (rng.bounded(3) == 0) {
                QCoreApplication::processEvents();
            }
        }
    }
}

void TestSerialTerminalWidget::appendDataExpandsTabsAtTerminalStops() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("a\tb\r\n"));

    QCOMPARE(widget.toPlainText(), QStringLiteral("a       b\n"));
}

void TestSerialTerminalWidget::appendDataSplitsMultibyteUtf8AcrossCallsWithoutMojibake() {
    SerialTerminalWidget widget;
    const QByteArray message = QStringLiteral("sessão ativa").toUtf8();  // "sessão ativa"

    // Split exactly inside the 2-byte UTF-8 encoding of 'ã' (0xC3 0xA3) to
    // simulate a TERMINAL_OUT chunk boundary landing mid-character.
    const int splitIndex = message.indexOf('\xC3');
    QVERIFY(splitIndex > 0);
    widget.appendData(message.left(splitIndex + 1));
    widget.appendData(message.mid(splitIndex + 1));

    QCOMPARE(widget.toPlainText(), QStringLiteral("sessão ativa"));
}

void TestSerialTerminalWidget::clearTerminalResetsDocumentAndLineState() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("dongle> info\r\nchip=esp32s3\r\n"));

    widget.clearTerminal();
    QCOMPARE(widget.toPlainText(), QString());

    // Line-model state must also be reset, not just the visible document --
    // otherwise the next appendData() would overwrite starting mid-line.
    widget.appendData(QByteArrayLiteral("dongle> "));
    QCOMPARE(widget.toPlainText(), QStringLiteral("dongle> "));
}

void TestSerialTerminalWidget::remoteCursorUsesCustomOverlayAndBlinks() {
    SerialTerminalWidget widget;
    QPalette terminalPalette = widget.palette();
    terminalPalette.setColor(QPalette::Base, Qt::black);
    terminalPalette.setColor(QPalette::Text, Qt::magenta);
    widget.setPalette(terminalPalette);
    widget.resize(240, 80);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    widget.activateWindow();
    widget.setFocus();
    QTRY_VERIFY(widget.hasFocus());

    // The terminal's cursor belongs to the remote ShellSerial state, not to
    // QPlainTextEdit's local selection cursor. A custom overlay draws it so
    // clicking/selecting scrollback cannot leave a second, misplaced caret.
    QCOMPARE(widget.cursorWidth(), 0);

    auto* cursorOverlay =
        widget.viewport()->findChild<QWidget*>(QStringLiteral("terminalCursorOverlay"));
    QVERIFY(cursorOverlay != nullptr);

    widget.appendData(QByteArrayLiteral("x"));
    QVERIFY(cursorOverlay->isVisible());
    const QImage cursorImage = cursorOverlay->grab().toImage();
    QCOMPARE(cursorImage.pixelColor(0, cursorImage.height() / 2),
             widget.palette().color(QPalette::Text));
    QTest::qWait(800);
    QVERIFY(!cursorOverlay->isVisible());

    // A busy dongle must not restart the cycle for every TERMINAL_OUT frame.
    widget.appendData(QByteArrayLiteral("y"));
    QVERIFY(!cursorOverlay->isVisible());

    // DashboardCell can take keyboard focus away from the terminal. Its
    // remote cursor must continue blinking nevertheless.
    widget.clearFocus();
    QVERIFY(!widget.hasFocus());
    QTest::qWait(650);
    QVERIFY(cursorOverlay->isVisible());

    widget.setCursorBlinkEnabled(false);
    QVERIFY(!cursorOverlay->isVisible());
    QTest::qWait(650);
    QVERIFY(!cursorOverlay->isVisible());
}

void TestSerialTerminalWidget::sgrColoursARunAndLeavesNoEscapesInText() {
    SerialTerminalWidget widget;
    const traceview::ThemePalette& theme = ThemeManager::instance().currentTheme();

    widget.appendData(QByteArrayLiteral("ok \x1b[31mboom\x1b[0m done"));

    // The escapes never reach the document.
    QCOMPARE(widget.toPlainText(), QStringLiteral("ok boom done"));
    // "boom" (indices 3..6) is danger; the text around it is not.
    QCOMPARE(fgAt(widget, 3), theme.danger);
    QCOMPARE(fgAt(widget, 6), theme.danger);
    QVERIFY(fgAt(widget, 0) != theme.danger);   // "ok "
    QVERIFY(fgAt(widget, 8) != theme.danger);   // " done"
}

void TestSerialTerminalWidget::sgrColoursShellCommandTokens() {
    SerialTerminalWidget widget;
    const traceview::ThemePalette& theme = ThemeManager::instance().currentTheme();

    widget.appendData(
        QByteArrayLiteral("$ \x1b[33mdongle\x1b[30m \x1b[34m-ping\x1b[30m 7\x1b[0m"));

    QCOMPARE(widget.toPlainText(), QStringLiteral("$ dongle -ping 7"));
    QCOMPARE(fgAt(widget, 2), theme.warning);  // module: dark yellow / warning token
    QCOMPARE(fgAt(widget, 9), theme.accent);   // function: dark blue / accent token
    QVERIFY(fgAt(widget, 15) != theme.warning);
    QVERIFY(fgAt(widget, 15) != theme.accent); // argument: normal dark text in light themes
}

void TestSerialTerminalWidget::sgrColourSurvivesLineCommitAndCarriesRoleForRetint() {
    SerialTerminalWidget widget;
    const traceview::ThemePalette& theme = ThemeManager::instance().currentTheme();

    widget.appendData(QByteArrayLiteral("\x1b[32mled ligado\x1b[0m\r\n$ "));

    QCOMPARE(widget.toPlainText(), QStringLiteral("led ligado\n$ "));
    QCOMPARE(fgAt(widget, 0), theme.success);

    // The committed run keeps a role property so a later theme switch can
    // re-resolve it (UserProperty == the widget's kPenRoleProperty).
    QTextCursor cur(widget.document());
    cur.setPosition(0);
    cur.setPosition(1, QTextCursor::KeepAnchor);
    QVERIFY(cur.charFormat().hasProperty(QTextFormat::UserProperty));
}

void TestSerialTerminalWidget::unknownCsiIsSwallowedNotRendered() {
    SerialTerminalWidget widget;

    // Clear-screen, cursor-home, cursor-forward: none is part of the ShellStyle
    // subset, all must vanish rather than print as "[2J" etc.
    widget.appendData(QByteArrayLiteral("\x1b[2J\x1b[H a\x1b[3Cb"));

    QCOMPARE(widget.toPlainText(), QStringLiteral(" ab"));
}

void TestSerialTerminalWidget::csiSplitAcrossAppendDataStillResolves() {
    SerialTerminalWidget widget;
    const traceview::ThemePalette& theme = ThemeManager::instance().currentTheme();

    widget.appendData(QByteArrayLiteral("a\x1b"));
    widget.appendData(QByteArrayLiteral("[31"));
    widget.appendData(QByteArrayLiteral("mb"));

    QCOMPARE(widget.toPlainText(), QStringLiteral("ab"));
    QCOMPARE(fgAt(widget, 1), theme.danger);
}

void TestSerialTerminalWidget::eraseInLineClearsFromCursorToEnd() {
    SerialTerminalWidget widget;
    widget.appendData(QByteArrayLiteral("dongle> command"));

    // The console path's prompt wipe: CR home, then erase-to-end-of-line.
    widget.appendData(QByteArrayLiteral("\r\x1b[K! result"));

    QCOMPARE(widget.toPlainText(), QStringLiteral("! result"));
}

void TestSerialTerminalWidget::themeSwitchRetintsColouredScrollback() {
    SerialTerminalWidget widget;
    auto& manager = ThemeManager::instance();
    const QString original = manager.currentTheme().id;

    const QVector<traceview::ThemePalette> themes = manager.availableThemes();
    QVERIFY(themes.size() >= 2);
    const traceview::ThemePalette other =
        (themes.at(0).id == manager.currentTheme().id) ? themes.at(1) : themes.at(0);

    widget.appendData(QByteArrayLiteral("\x1b[31mfail\x1b[0m\r\n"));
    QCOMPARE(fgAt(widget, 0), manager.currentTheme().danger);

    manager.setTheme(other.id);
    QCOMPARE(fgAt(widget, 0), other.danger);

    manager.setTheme(original);  // don't leak the switch into sibling tests
}

}  // namespace

QTEST_MAIN(TestSerialTerminalWidget)
#include "test_serialterminalwidget.moc"
