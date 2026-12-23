#pragma once

#include <QDialog>
#include <QString>

class QLabel;
class QPlainTextEdit;
class QWidget;

namespace traceview {

class DiagramScriptRuntime;

// Edits a device's script (opened from the script icon on its card) and
// shows its log: recentLog() first, then live. A script that is off says so
// with a button to run it; pressing OK on one from a project file without
// changing it does not turn it on, writing one does (ScriptTrust). OK closes only once the
// script evaluates. A script that failed has replaced the running one by
// then, so after Cancel the caller puts the saved one back
// (DiagramScriptRuntime::syncScript()).
class DiagramBlockConfigDialog : public QDialog {
    Q_OBJECT

public:
    DiagramBlockConfigDialog(const QString& blockLabel, const QString& initialScript,
                             DiagramScriptRuntime* runtime, QWidget* parent = nullptr);

    QString script() const;

private:
    void onAccept();
    // Accepts and starts the script as it is saved.
    void runSavedScript();
    void refreshOffNotice();

    QPlainTextEdit* m_scriptEdit;
    QPlainTextEdit* m_logView;
    QWidget* m_offNotice;
    QLabel* m_offText;
    QString m_initialText;
    DiagramScriptRuntime* m_runtime;
};

}  // namespace traceview
