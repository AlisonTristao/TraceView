#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QJsonArray>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QWheelEvent>
#include <QtTest>

#include "backend/controlcommand.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/widgets/controlconfigeditor.h"
#include "dashboard/widgets/controlwidgets.h"

using namespace traceview;

// What the control widgets send, and when: every command here can move a
// robot. The delivery side (slots, link drops) is in test_serialrobotcommand.

namespace {

QStringList sent(const QSignalSpy& spy) {
    QStringList out;
    for (const QList<QVariant>& args : spy) {
        out.append(QString::fromUtf8(args.at(0).toByteArray()));
    }
    return out;
}

QList<ControlCommandKind> kinds(const QSignalSpy& spy) {
    QList<ControlCommandKind> out;
    for (const QList<QVariant>& args : spy) {
        out.append(args.value(1).value<ControlCommandKind>());
    }
    return out;
}

QMessageBox* openQuestion() {
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget* widget : widgets) {
        if (auto* box = qobject_cast<QMessageBox*>(widget); box && box->isVisible()) {
            return box;
        }
    }
    return nullptr;
}

void answer(QMessageBox::StandardButton button) {
    QMessageBox* box = openQuestion();
    QVERIFY(box);
    QTest::mouseClick(box->button(button), Qt::LeftButton);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!openQuestion());
}

template <typename Inner, typename Widget>
Inner* inner(Widget& widget) {
    return static_cast<Inner*>(widget.template findChild<Inner*>());
}

QJsonObject dashboardWith(const QString& id, const QString& typeId, const QJsonObject& config) {
    const QJsonObject geometry{{"x", 0.0}, {"y", 0.0}, {"width", 0.25}, {"height", 0.25}};
    return {{"items",
             QJsonArray{QJsonObject{
                 {"id", id},
                 {"type", typeId},
                 {"layouts", QJsonObject{{"small", geometry}, {"medium", geometry},
                                         {"large", geometry}}},
                 {"config", config}}}}};
}

const QJsonObject kJog{{"mode", "momentary"}, {"onPress", "jog 1"}, {"onRelease", "jog 0"},
                       {"deviceId", "robot"}};

}  // namespace

class TestControlWidgets : public QObject {
    Q_OBJECT

private slots:
    void buttonSendsPressAndRelease();
    void hidingAHeldButtonReleasesItOnce();
    void disablingAHeldButtonReleasesIt();
    void editingAHeldButtonSendsTheOldRelease();
    void clearingTheDashboardReleasesAHeldButton_data();
    void clearingTheDashboardReleasesAHeldButton();
    void confirmedButtonSendsOnlyAfterYes();
    void confirmedMomentaryButtonIsNotLeftPressed();
    void questionIsWithdrawnWithItsButton();
    void confirmedToggleKeepsItsPositionUntilYes();
    void momentaryButtonCannotAskForConfirmation();
    void togglePositionSurvivesAWorkspaceSwitch();
    void sliderValueSurvivesAWorkspaceSwitch();
    void untouchedControlsStartAtTheirDefault();
    void anotherDevicesControlStartsAtItsDefault();
    void wheelOverASliderScrollsThePage();
    void keyboardStepsAreSentInOnReleaseMode();
    void theLastValueOfADragIsSettled();
    void removingASliderSendsWhatWasHeldBack();
};

void TestControlWidgets::buttonSendsPressAndRelease() {
    PushButtonWidget widget;
    widget.setConfig(kJog);
    QSignalSpy spy(&widget, &PushButtonWidget::sendRequested);
    QTest::mousePress(inner<QAbstractButton>(widget), Qt::LeftButton);
    QCOMPARE(sent(spy), QStringList{"jog 1"});
    QTest::mouseRelease(inner<QAbstractButton>(widget), Qt::LeftButton);
    QCOMPARE(sent(spy), (QStringList{"jog 1", "jog 0"}));
    QCOMPARE(kinds(spy),
             (QList{ControlCommandKind::Press, ControlCommandKind::Release}));
}

void TestControlWidgets::hidingAHeldButtonReleasesItOnce() {
    PushButtonWidget widget;
    widget.setConfig(kJog);
    widget.show();
    QSignalSpy spy(&widget, &PushButtonWidget::sendRequested);
    QTest::mousePress(inner<QAbstractButton>(widget), Qt::LeftButton);
    widget.hide();
    QCOMPARE(sent(spy), (QStringList{"jog 1", "jog 0"}));
    // The mouse button coming up later must not send it again.
    QTest::mouseRelease(inner<QAbstractButton>(widget), Qt::LeftButton);
    QCOMPARE(spy.count(), 2);
}

void TestControlWidgets::disablingAHeldButtonReleasesIt() {
    PushButtonWidget widget;
    widget.setConfig(kJog);
    QSignalSpy spy(&widget, &PushButtonWidget::sendRequested);
    QTest::mousePress(inner<QAbstractButton>(widget), Qt::LeftButton);
    widget.setEnabled(false);
    QCOMPARE(sent(spy), (QStringList{"jog 1", "jog 0"}));
}

void TestControlWidgets::editingAHeldButtonSendsTheOldRelease() {
    PushButtonWidget widget;
    widget.setConfig(kJog);
    QSignalSpy spy(&widget, &PushButtonWidget::sendRequested);
    QTest::mousePress(inner<QAbstractButton>(widget), Qt::LeftButton);
    QJsonObject relabelled = kJog;
    relabelled["label"] = "Forward";
    widget.setConfig(relabelled);
    QCOMPARE(spy.count(), 1);  // still the same command: keeps going
    QJsonObject edited = kJog;
    edited["onRelease"] = "arm 0";
    widget.setConfig(edited);
    QCOMPARE(sent(spy), (QStringList{"jog 1", "jog 0"}));
}

void TestControlWidgets::clearingTheDashboardReleasesAHeldButton_data() {
    QTest::addColumn<QString>("how");
    QTest::newRow("workspace switch") << "load";
    QTest::newRow("removed") << "remove";
    QTest::newRow("type change") << "type";
}

void TestControlWidgets::clearingTheDashboardReleasesAHeldButton() {
    QFETCH(QString, how);
    DashboardGrid grid;
    QPointer<PushButtonWidget> button;
    QStringList commands;
    connect(&grid, &DashboardGrid::widgetCreated, this, [&](DashboardWidget* widget) {
        if (auto* created = qobject_cast<PushButtonWidget*>(widget)) {
            button = created;
            connect(created, &PushButtonWidget::sendRequested, this,
                    [&, created](const QByteArray& command) {
                        // The bridge looks the device up here: it must still
                        // be there.
                        commands.append(QString::fromUtf8(command) + "@" +
                                        grid.configForWidget(created)["deviceId"].toString());
                    });
        }
    });
    grid.fromJson(dashboardWith("a", "push_button", kJog));
    QVERIFY(button);
    QTest::mousePress(inner<QAbstractButton>(*button), Qt::LeftButton);
    if (how == "load") {
        grid.fromJson(QJsonObject());
    } else if (how == "remove") {
        QCOMPARE(grid.removeItems({"a"}), 1);
    } else {
        QVERIFY(grid.changeItemType("a", "led"));
    }
    QCOMPARE(commands, (QStringList{"jog 1@robot", "jog 0@robot"}));
}

void TestControlWidgets::confirmedButtonSendsOnlyAfterYes() {
    PushButtonWidget widget;
    widget.setConfig({{"mode", "pulse"}, {"onPress", "erase"}, {"confirmBeforeSend", true},
                      {"repeatWhileHeld", true}, {"repeatIntervalMs", 10}});
    widget.show();
    QSignalSpy spy(&widget, &PushButtonWidget::sendRequested);
    QTest::mousePress(inner<QAbstractButton>(widget), Qt::LeftButton);
    QTest::qWait(40);
    QTest::mouseRelease(inner<QAbstractButton>(widget), Qt::LeftButton);
    QCOMPARE(spy.count(), 0);
    QVERIFY(openQuestion());
    QVERIFY(openQuestion()->text().contains("erase"));
    answer(QMessageBox::No);
    QCOMPARE(spy.count(), 0);

    QTest::mouseClick(inner<QAbstractButton>(widget), Qt::LeftButton);
    answer(QMessageBox::Yes);
    QCOMPARE(sent(spy), QStringList{"erase"});
}

void TestControlWidgets::confirmedMomentaryButtonIsNotLeftPressed() {
    PushButtonWidget widget;
    QJsonObject config = kJog;
    config["confirmBeforeSend"] = true;
    widget.setConfig(config);
    widget.show();
    QSignalSpy spy(&widget, &PushButtonWidget::sendRequested);
    QTest::mouseClick(inner<QAbstractButton>(widget), Qt::LeftButton);
    QCOMPARE(spy.count(), 0);
    answer(QMessageBox::Yes);
    QCOMPARE(sent(spy), (QStringList{"jog 1", "jog 0"}));
}

void TestControlWidgets::questionIsWithdrawnWithItsButton() {
    auto* widget = new PushButtonWidget;
    widget->setConfig({{"mode", "pulse"}, {"onPress", "erase"}, {"confirmBeforeSend", true}});
    widget->show();
    QSignalSpy spy(widget, &PushButtonWidget::sendRequested);
    QTest::mouseClick(inner<QAbstractButton>(*widget), Qt::LeftButton);
    QVERIFY(openQuestion());
    delete widget;
    QVERIFY(!openQuestion());
    QCOMPARE(spy.count(), 0);
}

void TestControlWidgets::confirmedToggleKeepsItsPositionUntilYes() {
    ToggleSwitchWidget widget;
    widget.setConfig(
        {{"onCommand", "motor on"}, {"offCommand", "motor off"}, {"confirmBeforeToggle", true}});
    widget.show();
    QSignalSpy spy(&widget, &ToggleSwitchWidget::sendRequested);
    auto* knob = inner<QAbstractButton>(widget);
    QTest::mouseClick(knob, Qt::LeftButton);
    QVERIFY(!knob->isChecked());
    QCOMPARE(spy.count(), 0);
    answer(QMessageBox::No);
    QVERIFY(!knob->isChecked());
    QCOMPARE(spy.count(), 0);

    QTest::mouseClick(knob, Qt::LeftButton);
    answer(QMessageBox::Yes);
    QVERIFY(knob->isChecked());
    QCOMPARE(sent(spy), QStringList{"motor on"});
}

void TestControlWidgets::momentaryButtonCannotAskForConfirmation() {
    PushButtonConfigEditor editor;
    const auto confirmBox = [&editor]() -> QCheckBox* {
        const QList<QCheckBox*> boxes = editor.findChildren<QCheckBox*>();
        for (QCheckBox* box : boxes) {
            if (box->text().startsWith("Confirm")) {
                return box;
            }
        }
        return nullptr;
    };
    QVERIFY(confirmBox());
    editor.setConfig({{"mode", "pulse"}, {"confirmBeforeSend", true}});
    QVERIFY(confirmBox()->isEnabled());
    editor.setConfig({{"mode", "momentary"}, {"confirmBeforeSend", true}});
    QVERIFY(!confirmBox()->isEnabled());
    QVERIFY(!confirmBox()->toolTip().isEmpty());
    QVERIFY(editor.config()["confirmBeforeSend"].toBool());  // the file keeps its value
}

void TestControlWidgets::togglePositionSurvivesAWorkspaceSwitch() {
    DashboardGrid grid;
    const QJsonObject here = dashboardWith(
        "t", "toggle_switch",
        {{"onCommand", "on"}, {"offCommand", "off"}, {"deviceId", "robot"}});
    grid.fromJson(here);
    QTest::mouseClick(grid.findChild<ToggleSwitchWidget*>()->findChild<QAbstractButton*>(),
                      Qt::LeftButton);
    const QJsonObject saved = grid.toJson();
    QVERIFY(!saved["items"].toArray()[0].toObject()["config"].toObject()["defaultState"].toBool());

    grid.fromJson(QJsonObject());
    grid.fromJson(saved);
    auto* rebuilt = grid.findChild<ToggleSwitchWidget*>();
    QSignalSpy spy(rebuilt, &ToggleSwitchWidget::sendRequested);
    QVERIFY(rebuilt->findChild<QAbstractButton*>()->isChecked());
    QCOMPARE(spy.count(), 0);
    // The next click turns it off, not on again.
    QTest::mouseClick(rebuilt->findChild<QAbstractButton*>(), Qt::LeftButton);
    QCOMPARE(sent(spy), QStringList{"off"});
}

void TestControlWidgets::sliderValueSurvivesAWorkspaceSwitch() {
    DashboardGrid grid;
    const QJsonObject here = dashboardWith(
        "s", "slider", {{"commandTemplate", "set {value}"}, {"deviceId", "robot"}});
    grid.fromJson(here);
    grid.findChild<SliderWidget*>()->findChild<QAbstractSlider*>()->setValue(90);
    grid.fromJson(QJsonObject());
    grid.fromJson(here);
    QCOMPARE(grid.findChild<SliderWidget*>()->findChild<QAbstractSlider*>()->value(), 90);
}

void TestControlWidgets::untouchedControlsStartAtTheirDefault() {
    DashboardGrid grid;
    grid.fromJson(dashboardWith("t", "toggle_switch", {{"defaultState", false}}));
    grid.fromJson(dashboardWith("t", "toggle_switch", {{"defaultState", true}}));
    QVERIFY(grid.findChild<ToggleSwitchWidget*>()->findChild<QAbstractButton*>()->isChecked());
}

void TestControlWidgets::anotherDevicesControlStartsAtItsDefault() {
    DashboardGrid grid;
    grid.fromJson(dashboardWith("t", "toggle_switch", {{"deviceId", "one"}}));
    QTest::mouseClick(grid.findChild<ToggleSwitchWidget*>()->findChild<QAbstractButton*>(),
                      Qt::LeftButton);
    grid.fromJson(dashboardWith("t", "toggle_switch", {{"deviceId", "two"}}));
    QVERIFY(!grid.findChild<ToggleSwitchWidget*>()->findChild<QAbstractButton*>()->isChecked());
}

void TestControlWidgets::wheelOverASliderScrollsThePage() {
    SliderWidget widget;
    widget.setConfig({{"commandTemplate", "set {value}"}});
    widget.resize(200, 60);
    QSignalSpy spy(&widget, &SliderWidget::sendRequested);
    auto* slider = inner<QAbstractSlider>(widget);
    QWheelEvent wheel(QPointF(5, 5), slider->mapToGlobal(QPointF(5, 5)), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(slider, &wheel);
    QCOMPARE(slider->value(), 50);
    QCOMPARE(spy.count(), 0);
    QVERIFY(!wheel.isAccepted());
}

void TestControlWidgets::keyboardStepsAreSentInOnReleaseMode() {
    SliderWidget widget;
    widget.setConfig({{"commandTemplate", "set {value}"}, {"sendMode", "onRelease"}});
    QSignalSpy spy(&widget, &SliderWidget::sendRequested);
    auto* slider = inner<QAbstractSlider>(widget);
    QTest::keyClick(slider, Qt::Key_Right);
    QTest::keyClick(slider, Qt::Key_Right);
    QCOMPARE(spy.count(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    QCOMPARE(sent(spy), QStringList{"set 52"});
    QTest::qWait(400);
    QCOMPARE(spy.count(), 1);
}

void TestControlWidgets::theLastValueOfADragIsSettled() {
    SliderWidget widget;
    widget.setConfig({{"commandTemplate", "set {value}"}, {"throttleMs", 5000}});
    QSignalSpy spy(&widget, &SliderWidget::sendRequested);
    auto* slider = inner<QAbstractSlider>(widget);
    slider->setSliderDown(true);
    slider->setSliderPosition(60);
    slider->setSliderPosition(70);
    slider->setSliderPosition(80);
    QCOMPARE(sent(spy), QStringList{"set 60"});  // throttled
    slider->setSliderDown(false);
    QCOMPARE(sent(spy), (QStringList{"set 60", "set 80", "set 80"}));
    QCOMPARE(kinds(spy), (QList{ControlCommandKind::Value, ControlCommandKind::Value,
                                ControlCommandKind::ValueSettled}));
}

void TestControlWidgets::removingASliderSendsWhatWasHeldBack() {
    SliderWidget widget;
    widget.setConfig({{"commandTemplate", "set {value}"}, {"sendMode", "onRelease"}});
    widget.show();
    QSignalSpy spy(&widget, &SliderWidget::sendRequested);
    QTest::keyClick(inner<QAbstractSlider>(widget), Qt::Key_Right);
    widget.hide();
    QCOMPARE(sent(spy), QStringList{"set 51"});
}

QTEST_MAIN(TestControlWidgets)
#include "test_controlwidgets.moc"
