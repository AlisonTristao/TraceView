#include "scriptreviewdialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "theme/dialogchrome.h"

namespace traceview {

namespace {
constexpr int kMaxNames = 8;
constexpr int kMaxNameLength = 60;
constexpr int kTextWidth = 420;
}  // namespace

ScriptReviewDialog::ScriptReviewDialog(const QStringList& deviceNames, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Run this project's scripts?"));

    auto* text = new QLabel(tr("These devices have a script that came with the project file and "
                               "was not accepted on this computer yet. A running script can send "
                               "commands to the device."),
                            this);
    text->setWordWrap(true);
    text->setMinimumWidth(kTextWidth);

    QStringList lines;
    for (const QString& name : deviceNames.mid(0, kMaxNames)) {
        lines.append(QString::fromUtf8("\xE2\x80\xA2 ") + name.simplified().left(kMaxNameLength));
    }
    if (deviceNames.size() > kMaxNames) {
        lines.append(tr("and %n more", nullptr, int(deviceNames.size() - kMaxNames)));
    }
    auto* names = new QLabel(this);
    names->setObjectName(QStringLiteral("scriptDevices"));
    // Names come from the file: never markup.
    names->setTextFormat(Qt::PlainText);
    names->setWordWrap(true);
    names->setText(lines.join('\n'));

    auto* later = new QLabel(tr("To read a script or turn it on later, click the script icon on "
                                "the device's card."),
                             this);
    later->setWordWrap(true);

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* run = buttons->addButton(tr("Run scripts"), QDialogButtonBox::AcceptRole);
    QPushButton* keepOff = buttons->addButton(tr("Keep off"), QDialogButtonBox::RejectRole);
    run->setAutoDefault(false);
    keepOff->setDefault(true);
    keepOff->setFocus();
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = DialogChrome::setupRootLayout(this);
    layout->addWidget(new DialogHeader(windowTitle(), QString(), this));
    layout->addWidget(text);
    layout->addWidget(names);
    layout->addWidget(later);
    layout->addLayout(DialogChrome::footer(buttons));
}

}  // namespace traceview
