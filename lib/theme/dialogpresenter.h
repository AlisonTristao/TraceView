#pragma once

#include <QLineEdit>
#include <QMessageBox>
#include <QString>
#include <functional>

class QDialog;
class QWidget;

namespace traceview {

// Single entry point for every dialog the app opens, so each one can be
// presented the way the current platform actually handles it.
//
// On desktop a pass-through to QDialog/QMessageBox. With embedding on
// (compact chrome: Android, or the Small/Medium preview), where a QDialog
// would be a stray undecorated window, the dialog is reparented onto an
// overlay over the host widget:
//
//   Style::Card -- centered card over a dimmed backdrop, sized to the
//                  dialog's own content and scrolling past ~90% of the
//                  screen. For short dialogs: About, Donate, login,
//                  confirmations, messages, text prompts.
//   Style::Page -- covers the whole host, with a top bar (back arrow +
//                  title) and scrolling content. For big dialogs: device
//                  config, shortcuts, user management, block scripts,
//                  notification history.
//
// Android's Back key rejects the topmost embedded dialog in both styles.
namespace DialogPresenter {

enum class Style { Card, Page };

// The widget embedded dialogs overlay -- MainWindow's m_appShell, so a
// desktop Small/Medium preview shows them inside the device frame, same
// as a real phone would.
void setHost(QWidget* host);
void setEmbedded(bool embedded);
bool embedded();

// Drop-in replacement for dialog.exec().
int exec(QDialog& dialog, Style style);

// Drop-in replacement for dialog->show()/raise()/activateWindow() on a
// non-modal dialog. An embedded dialog is released back to its original
// parent (hidden) once it finishes, so the same instance can be shown
// again later.
void show(QDialog* dialog, Style style);

// Same contracts as the QMessageBox/QInputDialog static functions of the
// same name. Closing an embedded one with Back counts as the escape
// button (No/Cancel/Close), like closing a QMessageBox's window does.
// Texts are shown as plain text, never as markup: they often quote names and
// errors sent by a device.
QMessageBox::StandardButton question(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
// A Yes/No question that does not wait: returns the shown dialog at once and
// runs `answered` when the user decides (closing it counts as No). For
// callers that must not sit in a nested event loop, where they could be
// deleted meanwhile. The dialog deletes itself.
QDialog* ask(QWidget* parent, const QString& title, const QString& text,
             std::function<void(bool yes)> answered);
void information(QWidget* parent, const QString& title, const QString& text);
void warning(QWidget* parent, const QString& title, const QString& text);
QString getText(QWidget* parent, const QString& title, const QString& label,
                QLineEdit::EchoMode echo = QLineEdit::Normal, const QString& text = {},
                bool* ok = nullptr);

// Two-button confirmation with custom button texts; true when the accept
// button was chosen.
bool confirm(QWidget* parent, const QString& title, const QString& text,
             const QString& acceptText, const QString& rejectText);

}  // namespace DialogPresenter

}  // namespace traceview
