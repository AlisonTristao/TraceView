#include "updatefaileddialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "theme/dialogchrome.h"

namespace traceview {

UpdateFailedDialog::UpdateFailedDialog(const QString& reason, QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Update not completed"));

    auto* header = new DialogHeader(
        windowTitle(), tr("Download the new version by hand, or report the problem."), this);
    auto* reasonLabel = new QLabel(reason, this);
    reasonLabel->setTextFormat(Qt::PlainText);
    reasonLabel->setWordWrap(true);
    reasonLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* buttons = new QDialogButtonBox(this);
    buttons->addButton(tr("Later"), QDialogButtonBox::RejectRole);
    auto* reportButton = buttons->addButton(tr("Report a problem"), QDialogButtonBox::ActionRole);
    auto* downloadButton =
        buttons->addButton(tr("Download manually"), QDialogButtonBox::AcceptRole);
    DialogChrome::setButtonVariant(downloadButton, "primary");
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(reportButton, &QPushButton::clicked, this, [this] {
        accept();
        emit reportRequested();
    });
    connect(downloadButton, &QPushButton::clicked, this, [this] {
        accept();
        emit manualDownloadRequested();
    });

    QVBoxLayout* layout = DialogChrome::setupRootLayout(this);
    layout->addWidget(header);
    layout->addWidget(reasonLabel);
    layout->addLayout(DialogChrome::footer(buttons, {}));
}

}  // namespace traceview
