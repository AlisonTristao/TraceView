#pragma once

#include <QDialog>
#include <QString>

class QPlainTextEdit;

namespace traceview {

class DiagramScriptRuntime;

// Edits a device's script (opened from the script icon on its card) and
// shows its log: recentLog() first, then live. OK closes only once the
// script parses; Cancel keeps the last working script running.
class DiagramBlockConfigDialog : public QDialog {
    Q_OBJECT

public:
    DiagramBlockConfigDialog(const QString& blockLabel, const QString& initialScript,
                             DiagramScriptRuntime* runtime, QWidget* parent = nullptr);

    QString script() const;

private:
    void onAccept();

    QPlainTextEdit* m_scriptEdit;
    QPlainTextEdit* m_logView;
    DiagramScriptRuntime* m_runtime;
};

}  // namespace traceview
