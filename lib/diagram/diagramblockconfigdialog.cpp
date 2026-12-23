#include "diagramblockconfigdialog.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include "diagramscriptruntime.h"
#include "scripttrust.h"
#include "theme/dialogchrome.h"
#include "theme/iconlibrary.h"
#include "traceview/thememanager.h"

namespace traceview {

namespace {
constexpr int kChevronSize = 14;

QWidget* buildHelpMenuContent(QWidget* parent) {
    auto* label = new QLabel(
        QObject::tr("<b>JavaScript</b>, run live against this device's real traffic.<br><br>"
                    "<b>Define to react to traffic:</b><br>"
                    "&nbsp;&nbsp;<code>onTelemetry(sample)</code> -- called for a telemetry "
                    "value already subscribed elsewhere (e.g. a Dashboard chart). "
                    "<code>sample</code> has <code>topicId</code>, <code>fieldId</code>, "
                    "<code>elementIndex</code>, <code>value</code>, <code>timestampUs</code>.<br>"
                    "&nbsp;&nbsp;<code>onTerminal(text)</code> -- called for each chunk of text "
                    "this device's console/serial channel sends back.<br>"
                    "&nbsp;&nbsp;<code>onConnectionChange(connected)</code> -- called when this "
                    "device connects or disconnects.<br>"
                    "&nbsp;&nbsp;<code>onStatus(text, severity)</code> -- called for a one-off "
                    "status update (session established/failed, a subscription rejected, a "
                    "sendCommand() result, ...) -- the same text the status bar shows. "
                    "<code>severity</code> is one of <code>\"info\"</code>, "
                    "<code>\"success\"</code>, <code>\"warning\"</code>, <code>\"error\"</code>.<br>"
                    "&nbsp;&nbsp;<code>onDeviceInfo(info)</code> -- called when this device "
                    "reports its info block (firmware version, chip, partition, ...). "
                    "<code>info</code> is an array of <code>{key, label, value}</code>.<br><br>"
                    "<b>Call any time:</b><br>"
                    "&nbsp;&nbsp;<code>device.log(text)</code> -- write to the output pane.<br>"
                    "&nbsp;&nbsp;<code>device.sendCommand(text)</code> -- send a command to "
                    "this device.<br>"
                    "&nbsp;&nbsp;<code>device.sendTerminal(text)</code> -- send text over its "
                    "console channel.<br>"
                    "&nbsp;&nbsp;<code>device.setInterval(fn, ms)</code> / "
                    "<code>device.clearInterval(id)</code> -- run <code>fn</code> every "
                    "<code>ms</code> milliseconds until cancelled.<br>"
                    "&nbsp;&nbsp;<code>device.setTimeout(fn, ms)</code> / "
                    "<code>device.clearTimeout(id)</code> -- run <code>fn</code> once, "
                    "<code>ms</code> milliseconds from now."),
        parent);
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setMargin(8);
    label->setMaximumWidth(360);
    return label;
}
}  // namespace

DiagramBlockConfigDialog::DiagramBlockConfigDialog(const QString& blockLabel,
                                                    const QString& initialScript,
                                                    DiagramScriptRuntime* runtime,
                                                    QWidget* parent)
    : QDialog(parent), m_runtime(runtime) {
    setWindowTitle(tr("Configure %1").arg(blockLabel));
    resize(560, 520);

    // API reference in a dropdown, leaving the space to code and output.
    auto* helpMenu = new QMenu(this);
    auto* helpAction = new QWidgetAction(helpMenu);
    helpAction->setDefaultWidget(buildHelpMenuContent(helpMenu));
    helpMenu->addAction(helpAction);

    auto* helpButton = new QToolButton(this);
    // A Lucide chevron instead of the native menu indicator, which the
    // stylesheet cannot centre. Right-to-left puts it after the text.
    helpButton->setText(tr("Help"));
    helpButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    helpButton->setLayoutDirection(Qt::RightToLeft);
    helpButton->setIconSize(QSize(kChevronSize, kChevronSize));
    helpButton->setPopupMode(QToolButton::InstantPopup);
    helpButton->setMenu(helpMenu);
    // Hide the native indicator (the chevron replaces it).
    helpButton->setStyleSheet("QToolButton::menu-indicator { image: none; width: 0px; }");

    // The help dropdown sits at the right end of the header.
    auto* header = new DialogHeader(windowTitle(), QString(), this);
    header->addTrailingWidget(helpButton);

    auto* splitter = new QSplitter(Qt::Vertical, this);

    m_scriptEdit = new QPlainTextEdit(splitter);
    m_scriptEdit->setPlaceholderText(tr("// Script for this block"));
    m_scriptEdit->setPlainText(initialScript);
    m_initialText = m_scriptEdit->toPlainText();
    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_scriptEdit->setFont(monoFont);
    splitter->addWidget(m_scriptEdit);

    m_logView = new QPlainTextEdit(splitter);
    m_logView->setReadOnly(true);
    m_logView->setPlaceholderText(tr("No log output yet"));
    m_logView->setFont(monoFont);
    m_logView->setPlainText(runtime->recentLog().join('\n'));
    m_logView->moveCursor(QTextCursor::End);
    splitter->addWidget(m_logView);

    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    const auto refreshIcons = [helpButton] {
        helpButton->setIcon(IconLibrary::instance().icon(
            QStringLiteral("lucide:chevron-down"),
            ThemeManager::instance().currentTheme().textSecondary, kChevronSize));
    };
    refreshIcons();
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [refreshIcons](const ThemePalette&) { refreshIcons(); });

    connect(m_runtime, &DiagramScriptRuntime::logMessage, m_logView, &QPlainTextEdit::appendPlainText);
    connect(m_runtime, &DiagramScriptRuntime::errorOccurred, this, [this](const QString& text) {
        m_logView->appendPlainText(tr("Error: %1").arg(text));
    });

    m_offNotice = new QWidget(this);
    auto* noticeLayout = new QHBoxLayout(m_offNotice);
    noticeLayout->setContentsMargins(0, 0, 0, 0);
    m_offText = new QLabel(m_offNotice);
    m_offText->setWordWrap(true);
    auto* runButton = new QPushButton(tr("Run script"), m_offNotice);
    runButton->setObjectName(QStringLiteral("runScriptButton"));
    runButton->setAutoDefault(false);
    noticeLayout->addWidget(m_offText, /*stretch=*/1);
    noticeLayout->addWidget(runButton);
    connect(runButton, &QPushButton::clicked, this, &DiagramBlockConfigDialog::runSavedScript);
    connect(m_runtime, &DiagramScriptRuntime::stateChanged, this,
            &DiagramBlockConfigDialog::refreshOffNotice);
    refreshOffNotice();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &DiagramBlockConfigDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = DialogChrome::setupRootLayout(this);
    layout->addWidget(header);
    layout->addWidget(m_offNotice);
    layout->addWidget(splitter, /*stretch=*/1);
    layout->addLayout(DialogChrome::footer(buttons));
}

QString DiagramBlockConfigDialog::script() const {
    return m_scriptEdit->toPlainText();
}

void DiagramBlockConfigDialog::refreshOffNotice() {
    const DiagramScriptRuntime::State state = m_runtime->state();
    if (state == DiagramScriptRuntime::State::Blocked) {
        m_offText->setText(tr("This script came with the project file and is off. Read it before "
                              "running it: it can send commands to the device."));
    } else if (state == DiagramScriptRuntime::State::Stopped) {
        m_offText->setText(tr("This script was stopped because one of its calls took too long."));
    }
    m_offNotice->setVisible(state == DiagramScriptRuntime::State::Blocked ||
                            state == DiagramScriptRuntime::State::Stopped);
}

void DiagramBlockConfigDialog::runSavedScript() {
    const QString saved = m_runtime->script();
    ScriptTrust::accept(saved);
    m_runtime->setScript(saved);
}

void DiagramBlockConfigDialog::onAccept() {
    const QString text = m_scriptEdit->toPlainText();
    if (m_runtime->state() == DiagramScriptRuntime::State::Blocked && text == m_initialText) {
        reject();  // only read it
        return;
    }
    ScriptTrust::accept(text);  // written here
    if (m_runtime->setScript(text)) {
        accept();
    }
    // On failure, setScript() has already emitted errorOccurred() (shown in
    // m_logView above) -- leave the dialog open so the operator can fix it.
}

}  // namespace traceview
