#pragma once

#include <QDialog>

namespace traceview {

// "Update not completed": shown when an update fails with TraceView open, or
// on the next launch when TraceView came back in the version it had left
// (SessionMarker::failedUpdateVersion()). Offers the report and the release
// page, since a failed updater can't be trusted to fix itself.
class UpdateFailedDialog : public QDialog {
    Q_OBJECT

public:
    explicit UpdateFailedDialog(const QString& reason, QWidget* parent = nullptr);

signals:
    void reportRequested();
    void manualDownloadRequested();
};

}  // namespace traceview
