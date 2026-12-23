#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QtTest>

#include "core/homepage.h"
#include "core/nearbyrobots.h"
#include "core/notificationlistview.h"
#include "diagnostics/notificationlog.h"
#include "theme/dialogchrome.h"
#include "theme/dialogpresenter.h"

using namespace traceview;

namespace {

// Looks like HTML: as markup it would load the image. A local file that does
// not exist, so a regression here reaches no network share.
const QString kMarkup = QStringLiteral("<img src=file:///nowhere/a>");

bool readAsMarkup(const QLabel* label) {
    return label->textFormat() == Qt::RichText ||
           (label->textFormat() == Qt::AutoText && Qt::mightBeRichText(label->text()));
}

// A tooltip has no text format: it is safe when Qt takes it as plain text, or
// when the markup in it is escaped.
bool safeToolTip(const QString& tip) {
    return !Qt::mightBeRichText(tip) || !tip.contains(QLatin1String("<img"));
}

// Runs `open` (which blocks in a dialog) and returns how many labels showed
// kMarkup in it, or -1 when one read it as markup.
template <typename Open>
int labelsShowingMarkup(Open open) {
    int count = 0;
    QTimer::singleShot(0, qApp, [&count] {
        const QList<QWidget*> widgets = QApplication::allWidgets();
        for (const QWidget* widget : widgets) {
            const auto* label = qobject_cast<const QLabel*>(widget);
            if (label == nullptr || !label->isVisible() || !label->text().contains(kMarkup)) {
                continue;
            }
            if (readAsMarkup(label)) count = -1000;
            ++count;
        }
        for (QWidget* widget : widgets) {
            if (auto* dialog = qobject_cast<QDialog*>(widget)) dialog->reject();
        }
    });
    open();
    return count < 0 ? -1 : count;
}

}  // namespace

class TestUntrustedText : public QObject {
    Q_OBJECT

private slots:
    void tooltipsAreEscapedOnlyWhenNeeded() {
        QCOMPARE(DialogChrome::plainToolTip(QStringLiteral("a < b\nc")), QStringLiteral("a < b\nc"));
        const QString tip = DialogChrome::plainToolTip(kMarkup);
        QVERIFY(safeToolTip(tip));
        QVERIFY(tip.contains(QLatin1String("&lt;img")));
    }

    void chromeLabelsArePlain() {
        QWidget parent;
        QVERIFY(!readAsMarkup(DialogChrome::hintLabel(kMarkup, &parent)));
        auto* header = new DialogHeader(kMarkup, kMarkup, &parent);
        header->badge()->setStatus(kMarkup, StatusBadge::Tone::Accent);
        const QList<QLabel*> labels = header->findChildren<QLabel*>();
        QCOMPARE(labels.size(), 3);
        for (const QLabel* label : labels) QVERIFY(!readAsMarkup(label));
    }

    void messageDialogsArePlain_data() {
        QTest::addColumn<bool>("embedded");
        QTest::newRow("native") << false;
        QTest::newRow("embedded") << true;
    }
    void messageDialogsArePlain() {
        QFETCH(bool, embedded);
        QWidget host;
        host.resize(600, 500);
        host.show();
        DialogPresenter::setHost(&host);
        DialogPresenter::setEmbedded(embedded);
        QCOMPARE(labelsShowingMarkup([&] { DialogPresenter::warning(&host, "t", kMarkup); }), 1);
        QCOMPARE(labelsShowingMarkup([&] { DialogPresenter::information(&host, "t", kMarkup); }), 1);
        QCOMPARE(labelsShowingMarkup([&] { DialogPresenter::question(&host, "t", kMarkup); }), 1);
        QCOMPARE(labelsShowingMarkup(
                     [&] { DialogPresenter::confirm(&host, "t", kMarkup, "Yes", "No"); }),
                 1);
        if (!embedded) {
            QDialog* box = DialogPresenter::ask(&host, "t", kMarkup, [](bool) {});
            for (const QLabel* label : box->findChildren<QLabel*>()) QVERIFY(!readAsMarkup(label));
            box->reject();
        }
        DialogPresenter::setEmbedded(false);
        DialogPresenter::setHost(nullptr);
    }

    void homePageShowsRobotNamesAsText() {
        NearbyRobotsService nearby;
        HomePage page(&nearby);
        page.resize(1200, 800);
        HomeDevice device;
        device.id = QStringLiteral("d1");
        device.name = kMarkup;
        page.setDevices({device});
        HomeProjectSummary project;
        project.title = kMarkup;
        project.workspaces = {{"w1", kMarkup, QString(), 0}, {"w2", kMarkup, QString(), 0}};
        page.setProjectSummary(project);

        int tips = 0;
        const QList<QWidget*> widgets = page.findChildren<QWidget*>();
        for (const QWidget* widget : widgets) {
            QVERIFY2(safeToolTip(widget->toolTip()), qPrintable(widget->toolTip()));
            tips += widget->toolTip().contains(QLatin1String("&lt;img")) ? 1 : 0;
            if (const auto* label = qobject_cast<const QLabel*>(widget)) {
                // The robot's and the project's name labels carry their full
                // text in the tooltip, whatever part of it fits.
                if (label->toolTip().contains(QLatin1String("img src"))) {
                    QCOMPARE(label->textFormat(), Qt::PlainText);
                }
            }
        }
        QVERIFY(tips >= 4);  // project, robot and both workspaces
    }

    void notificationToolTipsArePlain() {
        NotificationLog log;
        NotificationEntry entry;
        entry.text = kMarkup;
        log.append(entry);
        NotificationListView view(&log, /*showPin=*/false);
        auto* list = view.findChild<QListWidget*>();
        QVERIFY(list != nullptr);
        QCOMPARE(list->count(), 1);
        QVERIFY(safeToolTip(list->item(0)->toolTip()));
    }
};

QTEST_MAIN(TestUntrustedText)
#include "test_untrustedtext.moc"
