#pragma once

#include <QDialog>
#include <QStringList>

namespace traceview {

// Asks whether the device scripts that came with a project file may run,
// naming the devices. Accepted = run them; the default is to keep them off.
class ScriptReviewDialog : public QDialog {
    Q_OBJECT

public:
    explicit ScriptReviewDialog(const QStringList& deviceNames, QWidget* parent = nullptr);
};

}  // namespace traceview
