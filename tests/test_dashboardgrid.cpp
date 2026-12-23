#include <QAction>
#include <QApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <QPointer>
#include <QSignalSpy>
#include <QStringList>
#include <QTimer>
#include <QtTest>

#include "dashboard/dashboardcell.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/dashboarditem.h"
#include "dashboard/dashboardwidget.h"
#include "dashboard/widgets/chartwidgets.h"
#include "dashboard/widgets/controlwidgets.h"
#include "traceview/framestyle.h"
#include "traceview/thememanager.h"

using traceview::DashboardBreakpoint;
using traceview::DashboardCell;
using traceview::DashboardGrid;
using traceview::DashboardItem;
using traceview::DashboardLayerEntry;
using traceview::DashboardWidget;
using traceview::ThemeManager;

namespace {

constexpr QRgb kContentColor = qRgb(214, 44, 79);

class SolidContentWidget final : public DashboardWidget {
public:
    explicit SolidContentWidget(bool wantsHeader, QWidget* parent = nullptr)
        : DashboardWidget(parent), m_wantsHeader(wantsHeader) {}

    bool wantsCellHeader() const override {
        return m_wantsHeader;
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor::fromRgb(kContentColor));
    }

private:
    bool m_wantsHeader;
};

int colorDistance(const QColor& a, const QColor& b) {
    return qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue());
}

// None of these tests ever touch the screen-size breakpoint toggle, so every
// edit lands in the default Large layout -- geometry now lives nested under
// item["layouts"]["large"] rather than flat item["x"]/["width"]/etc. (see
// dashboarditem.h), and every assertion below needs that same path.
QJsonObject largeGeometry(const QJsonObject& item) {
    return item.value("layouts").toObject().value("large").toObject();
}

// palette.border is a deliberately translucent "subtle divider" token (see
// "Border contrast" in docs/VISUAL_IDENTITY.md) -- it never covers what's
// beneath it fully opaquely, so a pixel rendered under it must be compared
// against this composite, not against the raw token color.
QColor blendOver(const QColor& fg, const QColor& bg) {
    const qreal a = fg.alphaF();
    return QColor::fromRgbF(fg.redF() * a + bg.redF() * (1.0 - a),
                            fg.greenF() * a + bg.greenF() * (1.0 - a),
                            fg.blueF() * a + bg.blueF() * (1.0 - a));
}

class TestDashboardGrid : public QObject {
    Q_OBJECT

private slots:
    void addItemPushesUndoableCommand();
    void ledGoesOutWhenItsDeviceDrops();
    void removeSelectedPushesUndoableCommand();
    void renameSelectedUpdatesDisplayName();
    void setSelectedKeyRejectsDuplicateKeys();
    void changeSelectedConfigIsUndoable();
    void gearViewConfigIsStoredAndSurvivesEditorEdits();
    void changeSelectedTypeIsUndoable();
    void toJsonFromJsonRoundTrips();
    void addItemSeedsEachBreakpointWithItsOwnDefault();
    void growCanvasAddsRoomBelowWithoutStretchingItems();
    void breakpointDragOnlyAffectsThatBreakpoint();
    void setBreakpointClearsSelectionAndEmitsSignal();
    void toJsonFromJsonRoundTripsActiveBreakpoint();
    void growShrinkCanvasHeightAffectsOnlySmallMedium();
    void toJsonFromJsonRoundTripsCanvasHeightMultiplier();
    void fromJsonSnapsOffGridItemsToTheirGrid();
    void dragMovesAndSnapsToNearestGridCell();
    void gridPrecisionRoundTripsAndRejectsNonMultiples();
    void dragSnapsToFinerLinesAtHigherPrecision();
    void loweringPrecisionNeverMovesWidgets();
    void dragOntoAnotherItemIsNowAllowed();
    void resizeChangesGeometryWithUndo();
    void resizeClampsToMinimumSize();
    void cellHasIdleBorderAndSelectedBorderOverlaysIt();
    void squareCornerPatchesDoNotCreateHoles();
    void zOrderActionsReorderStackAndAreUndoable();
    void selectionDoesNotChangePersistedZOrder();
    void ctrlClickTogglesSelectionAndWholeGroupAsUnit();
    void printedChartsAreNumberedInReadingOrder();
    void rubberBandSelectsAndDragsMultipleItemsRigidly();
    void groupAndUngroupAreUndoable();
    void removeSelectedRemovesWholeMultiSelectionWithUndo();
    void insertItemKeepsGivenFieldsAndFillsMissingLayouts();
    void insertItemRejectsUnknownTypeAndTakenKey();
    void itemAddressedEditsAreUndoableAndLeaveSelectionAlone();
    void setItemGeometryRejectsOffCanvas();
    void widgetsOfUnknownTypesSurviveLoadAndSave();
    void openGearMenuSurvivesItsWidgetGoingAway();
    void gearMenuAppliesOptionsAndGoesAwayWhenClosed();
    void undoingARemoveRestoresTheLayer();
    void changingATypeKeepsTheLayerOnScreen();
    void undoNeverLeavesAWidgetBelowTheCanvas();
    void pasteStaysInsideEveryLayoutsCanvas();
    void repeatedItemIdsAreToldApart();
};

void TestDashboardGrid::ledGoesOutWhenItsDeviceDrops() {
    DashboardGrid grid;
    grid.fromJson({{"items", QJsonArray{QJsonObject{{"id", "led"},
                                                    {"type", "led"},
                                                    {"key", "led"},
                                                    {"x", 0.0},
                                                    {"y", 0.0},
                                                    {"width", 0.5},
                                                    {"height", 0.5},
                                                    {"config", QJsonObject{{"deviceId", "dev"},
                                                                           {"sourceId", "0x1"},
                                                                           {"topicId", "0x0101"},
                                                                           {"fieldId", 2}}}}}}});
    auto* led = dynamic_cast<traceview::LedWidget*>(grid.keyedWidgets().value("led"));
    QVERIFY(led);
    grid.setDeviceConnected("dev", true);
    led->onFieldSample({1, 0x0101, 2, 0}, 0, 1.0);
    QVERIFY(led->isOn());

    grid.setDeviceConnected("other", true);
    grid.setDeviceConnected("other", false);
    QVERIFY(led->isOn());
    grid.setDeviceConnected("dev", false);
    QVERIFY(!led->isOn());

    // Back, it waits for a new reading.
    grid.setDeviceConnected("dev", true);
    QVERIFY(!led->isOn());
}

void TestDashboardGrid::addItemPushesUndoableCommand() {
    DashboardGrid grid;
    QCOMPARE(grid.undoStack()->count(), 0);

    grid.addItem("dummy_line");
    QCOMPARE(grid.undoStack()->count(), 1);
    QVERIFY(!grid.selectedItemId().isEmpty());
    QCOMPARE(grid.toJson().value("items").toArray().size(), 1);

    grid.undoStack()->undo();
    QVERIFY(grid.toJson().value("items").toArray().isEmpty());
    QVERIFY(grid.selectedItemId().isEmpty());

    grid.undoStack()->redo();
    QCOMPARE(grid.toJson().value("items").toArray().size(), 1);
}

void TestDashboardGrid::removeSelectedPushesUndoableCommand() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString itemId = grid.selectedItemId();
    grid.undoStack()->clear();  // isolate the Remove command from the Add above

    grid.removeSelected();
    QCOMPARE(grid.undoStack()->count(), 1);
    QVERIFY(grid.toJson().value("items").toArray().isEmpty());

    grid.undoStack()->undo();
    QCOMPARE(grid.toJson().value("items").toArray().size(), 1);
    QCOMPARE(grid.selectedItemId(),
             itemId);  // RemoveWidgetCommand::undo() reselects the restored item

    grid.undoStack()->redo();
    QVERIFY(grid.toJson().value("items").toArray().isEmpty());
}

void TestDashboardGrid::renameSelectedUpdatesDisplayName() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString defaultName = grid.selectedItemDisplayName();
    QVERIFY(!defaultName.isEmpty());  // falls back to WidgetRegistry's display name

    grid.renameSelected("Custom Name");
    QCOMPARE(grid.selectedItemDisplayName(), QString("Custom Name"));

    grid.undoStack()->undo();
    QCOMPARE(grid.selectedItemDisplayName(), defaultName);

    grid.undoStack()->redo();
    QCOMPARE(grid.selectedItemDisplayName(), QString("Custom Name"));
}

void TestDashboardGrid::setSelectedKeyRejectsDuplicateKeys() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString firstId = grid.selectedItemId();
    QVERIFY(grid.setSelectedKey("shared"));
    QCOMPARE(grid.selectedItemKey(), QString("shared"));

    grid.addItem("dummy_bar");
    QVERIFY(grid.selectedItemId() != firstId);
    QVERIFY(!grid.setSelectedKey("shared"));  // already used by the first item
    QVERIFY(grid.selectedItemKey().isEmpty());

    QVERIFY(grid.setSelectedKey("unique"));
    grid.undoStack()->undo();  // undoes the successful SetItemKeyCommand above
    QVERIFY(grid.selectedItemKey().isEmpty());
}

void TestDashboardGrid::changeSelectedConfigIsUndoable() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    QVERIFY(grid.selectedItemConfig().isEmpty());

    QJsonObject config;
    config["series"] = 2;
    grid.changeSelectedConfig(config);
    QCOMPARE(grid.selectedItemConfig(), config);

    grid.undoStack()->undo();
    QVERIFY(grid.selectedItemConfig().isEmpty());

    grid.undoStack()->redo();
    QCOMPARE(grid.selectedItemConfig(), config);
}

// The header gear menu stores its view state under config["view"]; the
// properties panel editors rebuild the config without that key, and must
// not wipe it.
void TestDashboardGrid::gearViewConfigIsStoredAndSurvivesEditorEdits() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell);

    QJsonObject view;
    view["style"] = "engineering";
    emit cell->viewConfigChanged(cell->itemId(), view);
    QCOMPARE(grid.selectedItemConfig().value("view").toObject(), view);

    QJsonObject edited;
    edited["series"] = 2;
    grid.changeSelectedConfig(edited);
    QCOMPARE(grid.selectedItemConfig().value("series").toInt(), 2);
    QCOMPARE(grid.selectedItemConfig().value("view").toObject(), view);

    grid.undoStack()->undo();  // the editor edit
    grid.undoStack()->undo();  // the gear change
    QVERIFY(!grid.selectedItemConfig().contains("view"));
}

void TestDashboardGrid::changeSelectedTypeIsUndoable() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    QCOMPARE(grid.selectedItemTypeId(), QString("dummy_line"));

    grid.changeSelectedType("dummy_bar");
    QCOMPARE(grid.selectedItemTypeId(), QString("dummy_bar"));

    grid.undoStack()->undo();
    QCOMPARE(grid.selectedItemTypeId(), QString("dummy_line"));

    grid.undoStack()->redo();
    QCOMPARE(grid.selectedItemTypeId(), QString("dummy_bar"));
}

void TestDashboardGrid::toJsonFromJsonRoundTrips() {
    DashboardGrid source;
    source.addItem("dummy_line");
    source.renameSelected("Chart A");
    QVERIFY(source.setSelectedKey("chartA"));

    source.addItem("push_button");
    source.renameSelected("Button B");

    const QJsonObject json = source.toJson();
    QCOMPARE(json.value("items").toArray().size(), 2);

    DashboardGrid target;
    target.fromJson(json);
    QCOMPARE(target.toJson(), json);
}

void TestDashboardGrid::addItemSeedsEachBreakpointWithItsOwnDefault() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    grid.addItem("dummy_line");

    const QJsonArray items = grid.toJson().value("items").toArray();
    const QJsonObject first = items.at(0).toObject().value("layouts").toObject();
    const QJsonObject second = items.at(1).toObject().value("layouts").toObject();
    // Each screen size seeds its own default footprint in its own cells (see
    // kGridSpecs): full width on a phone, half on a tablet, 16/60 on a
    // notebook.
    QCOMPARE(first.value("small").toObject().value("width").toDouble(), 1.0);
    QCOMPARE(first.value("medium").toObject().value("width").toDouble(), 0.5);
    QCOMPARE(first.value("large").toObject().value("width").toDouble(), 16.0 / 60.0);
    // ...and a second item lands in each layout's own next free spot: below
    // the full-width first item on a phone, beside it on a notebook.
    QCOMPARE(second.value("small").toObject().value("x").toDouble(), 0.0);
    QCOMPARE(second.value("small").toObject().value("y").toDouble(), 7.0 / 20.0);
    QCOMPARE(second.value("large").toObject().value("x").toDouble(), 16.0 / 60.0);
    QCOMPARE(second.value("large").toObject().value("y").toDouble(), 0.0);
}

void TestDashboardGrid::growCanvasAddsRoomBelowWithoutStretchingItems() {
    DashboardGrid grid;
    grid.resize(360, 500);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));
    grid.setBreakpoint(DashboardBreakpoint::Small);
    grid.addItem("dummy_line");
    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell);
    const int heightBefore = cell->height();

    // What MainWindow::applyBreakpointViewport() does after a grow: the
    // canvas becomes page-height x multiplier tall.
    grid.growCanvasHeight();
    const double pages = grid.canvasHeightMultiplier(DashboardBreakpoint::Small);
    grid.resize(360, qRound(500 * pages));
    QVERIFY(qAbs(cell->height() - heightBefore) <= 1);

    // An item parked in the new room keeps shrinking from cutting it off.
    grid.addItem("dummy_line");
    const QJsonObject json = grid.toJson();
    QJsonObject edited = json;
    QJsonArray items = json.value("items").toArray();
    QJsonObject second = items.at(1).toObject();
    QJsonObject layouts = second.value("layouts").toObject();
    QJsonObject small = layouts.value("small").toObject();
    small["y"] = pages - small.value("height").toDouble();
    layouts["small"] = small;
    second["layouts"] = layouts;
    items[1] = second;
    edited["items"] = items;
    grid.fromJson(edited);
    grid.shrinkCanvasHeight();
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Small), pages);
}

void TestDashboardGrid::breakpointDragOnlyAffectsThatBreakpoint() {
    DashboardGrid grid;
    // Same 8px-per-cell setup as dragMovesAndSnapsToNearestGridCell below.
    grid.resize(496, 336);
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");  // default size, auto-placed at (0,0), all breakpoints identical
    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell != nullptr);

    QCOMPARE(grid.currentBreakpoint(), DashboardBreakpoint::Large);

    // Drag while Large (the default) is the active breakpoint.
    const QPoint headerPoint(80, 10);
    const QPoint dragged = headerPoint + QPoint(27, 13);
    QTest::mousePress(cell, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QTest::mouseMove(cell, dragged);
    QTest::mouseRelease(cell, Qt::LeftButton, Qt::NoModifier, dragged);

    const QJsonObject item = grid.toJson().value("items").toArray().first().toObject();
    const QJsonObject layouts = item.value("layouts").toObject();
    // Large moved (same assertion as dragMovesAndSnapsToNearestGridCell)...
    QCOMPARE(layouts.value("large").toObject().value("x").toDouble(), 3.0 / 60.0);
    QCOMPARE(layouts.value("large").toObject().value("y").toDouble(), 2.0 / 40.0);
    // ...but Small/Medium, never shown during that drag, must be untouched --
    // this is exactly the bug per-breakpoint geometry could regress into:
    // applyMove()/applyResize() writing through to whichever breakpoint is
    // merely *active* has to stay scoped to it, not leak into the others.
    QCOMPARE(layouts.value("small").toObject().value("x").toDouble(), 0.0);
    QCOMPARE(layouts.value("small").toObject().value("y").toDouble(), 0.0);
    QCOMPARE(layouts.value("medium").toObject().value("x").toDouble(), 0.0);
    QCOMPARE(layouts.value("medium").toObject().value("y").toDouble(), 0.0);
}

void TestDashboardGrid::setBreakpointClearsSelectionAndEmitsSignal() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    QVERIFY(!grid.selectedItemId().isEmpty());

    QSignalSpy breakpointSpy(&grid, &DashboardGrid::breakpointChanged);
    grid.setBreakpoint(DashboardBreakpoint::Small);
    QCOMPARE(grid.currentBreakpoint(), DashboardBreakpoint::Small);
    QVERIFY(grid.selectedItemId().isEmpty());  // outgoing breakpoint's selection doesn't carry over
    QCOMPARE(breakpointSpy.count(), 1);

    // Setting it to what it already is must not re-emit or re-clear.
    grid.selectItem(grid.layerEntries().first().id);
    grid.setBreakpoint(DashboardBreakpoint::Small);
    QCOMPARE(breakpointSpy.count(), 1);
    QVERIFY(!grid.selectedItemId().isEmpty());
}

void TestDashboardGrid::toJsonFromJsonRoundTripsActiveBreakpoint() {
    DashboardGrid source;
    source.addItem("dummy_line");
    source.setBreakpoint(DashboardBreakpoint::Medium);

    const QJsonObject json = source.toJson();
    QCOMPARE(json.value("breakpoint").toString(), QString("medium"));

    DashboardGrid target;
    target.fromJson(json);
    QCOMPARE(target.currentBreakpoint(), DashboardBreakpoint::Medium);

    // A project saved before per-screen-size layouts existed has no
    // "breakpoint" field at all -- must default to Large.
    DashboardGrid legacyTarget;
    QJsonObject legacyJson = json;
    legacyJson.remove("breakpoint");
    legacyTarget.fromJson(legacyJson);
    QCOMPARE(legacyTarget.currentBreakpoint(), DashboardBreakpoint::Large);
}

void TestDashboardGrid::growShrinkCanvasHeightAffectsOnlySmallMedium() {
    DashboardGrid grid;
    grid.resize(400, 300);
    QCOMPARE(grid.currentBreakpoint(), DashboardBreakpoint::Large);

    // The grown height used to show up in the grid's own sizeHint(); it now
    // lives in canvasHeightMultiplier(), which DevicePreviewFrame reads to
    // size its device rect (see DashboardGrid::contentSize()). The grid's
    // own size hint is a fixed floor again, so assert that too -- a
    // regression there would silently reintroduce the old coupling.
    const QSize floorHint = grid.sizeHint();

    grid.growCanvasHeight();  // no-op on Large
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Large), 0.0);
    QCOMPARE(grid.sizeHint(), floorHint);

    grid.setBreakpoint(DashboardBreakpoint::Small);
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Small), 0.0);
    grid.growCanvasHeight();
    const double smallGrown = grid.canvasHeightMultiplier(DashboardBreakpoint::Small);
    QVERIFY(smallGrown > 0.0);
    QCOMPARE(grid.sizeHint(), floorHint);  // never grows the grid itself

    grid.growCanvasHeight();
    QVERIFY(grid.canvasHeightMultiplier(DashboardBreakpoint::Small) > smallGrown);

    grid.shrinkCanvasHeight();
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Small), smallGrown);

    grid.shrinkCanvasHeight();
    // Back to (or past) the starting point -- resets fully to "off", same
    // as before any growth, rather than leaving a barely-grown canvas.
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Small), 0.0);

    // Medium's own growth is independent of Small's.
    grid.setBreakpoint(DashboardBreakpoint::Medium);
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Medium), 0.0);
    grid.growCanvasHeight();
    QVERIFY(grid.canvasHeightMultiplier(DashboardBreakpoint::Medium) > 0.0);
    // Small's own earlier reset is untouched by Medium's growth.
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Small), 0.0);
}

void TestDashboardGrid::toJsonFromJsonRoundTripsCanvasHeightMultiplier() {
    DashboardGrid source;
    source.resize(400, 300);
    source.setBreakpoint(DashboardBreakpoint::Small);
    source.growCanvasHeight();
    source.growCanvasHeight();

    const QJsonObject json = source.toJson();
    const QJsonObject multipliers = json.value("canvasHeightMultiplier").toObject();
    QCOMPARE(multipliers.value("small").toDouble(), 1.4);
    QCOMPARE(multipliers.value("medium").toDouble(), 0.0);

    DashboardGrid target;
    target.resize(400, 300);
    target.fromJson(json);
    QCOMPARE(target.sizeHint(), source.sizeHint());

    // A project saved before this feature existed has no
    // "canvasHeightMultiplier" object at all -- must default to off (0.0),
    // same as a brand-new grid.
    DashboardGrid legacyTarget;
    legacyTarget.resize(400, 300);
    QJsonObject legacyJson = json;
    legacyJson.remove("canvasHeightMultiplier");
    legacyTarget.fromJson(legacyJson);
    QCOMPARE(legacyTarget.sizeHint(), QSize(320, 240));
}

void TestDashboardGrid::fromJsonSnapsOffGridItemsToTheirGrid() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    QJsonObject json = grid.toJson();
    QJsonArray items = json.value("items").toArray();
    QJsonObject item = items.at(0).toObject();
    QJsonObject layouts = item.value("layouts").toObject();
    const QJsonObject large = layouts.value("large").toObject();
    // Between the phone grid's lines (24 columns x 40 rows per page), as a
    // layout from the older 12x20 phone grid rescaled by hand could be.
    QJsonObject small;
    small["x"] = 2.4 / 24.0;
    small["y"] = 13.2 / 40.0;
    small["width"] = 11.04 / 24.0;
    small["height"] = 8.0 / 40.0;
    layouts["small"] = small;
    item["layouts"] = layouts;
    items[0] = item;
    json["items"] = items;

    grid.fromJson(json);
    const QJsonObject loaded =
        grid.toJson().value("items").toArray().at(0).toObject().value("layouts").toObject();
    const QJsonObject snapped = loaded.value("small").toObject();
    // To the finest precision's lines (quarter cells), whatever precision the
    // workspace uses -- see DashboardGrid::setGridPrecision().
    QCOMPARE(snapped.value("x").toDouble(), 2.5 / 24.0);
    QCOMPARE(snapped.value("y").toDouble(), 13.25 / 40.0);
    QCOMPARE(snapped.value("width").toDouble(), 11.0 / 24.0);
    QCOMPARE(snapped.value("height").toDouble(), 8.0 / 40.0);
    // Already on its own grid -- untouched.
    QCOMPARE(loaded.value("large").toObject(), large);
}

void TestDashboardGrid::dragMovesAndSnapsToNearestGridCell() {
    DashboardGrid grid;
    // 496x336 total => 480x320 usable area (8px margin each side, see
    // kMargin in dashboardgrid.cpp) => exactly 8px per grid column (60
    // cols) and 8px per grid row (40 rows), so pixel deltas below map to
    // whole-cell fractions without float rounding noise in the assertions.
    grid.resize(496, 336);
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");  // default size 16/60 x 12/40, auto-placed at (0,0)

    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell != nullptr);

    const QPoint headerPoint(80, 10);  // inside the cell's 24px header strip
    // A delta that is NOT an exact multiple of the 8px cell size (27px,
    // 13px) to prove the drag snaps to the nearest grid cell instead of
    // landing at a sub-cell offset.
    const QPoint dragged = headerPoint + QPoint(27, 13);

    QTest::mousePress(cell, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QTest::mouseMove(cell, dragged);
    QTest::mouseRelease(cell, Qt::LeftButton, Qt::NoModifier, dragged);

    QJsonObject item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("x").toDouble(), 3.0 / 60.0);  // 27px snapped to 3 columns
    QCOMPARE(largeGeometry(item).value("y").toDouble(), 2.0 / 40.0);  // 13px snapped to 2 rows

    QCOMPARE(grid.undoStack()->count(), 2);  // AddWidgetCommand + MoveWidgetsCommand
    grid.undoStack()->undo();
    item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("x").toDouble(), 0.0);
    QCOMPARE(largeGeometry(item).value("y").toDouble(), 0.0);

    grid.undoStack()->redo();
    item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("x").toDouble(), 3.0 / 60.0);
}

void TestDashboardGrid::gridPrecisionRoundTripsAndRejectsNonMultiples() {
    DashboardGrid grid;
    QCOMPARE(grid.gridPrecision(), 1);
    QSignalSpy spy(&grid, &DashboardGrid::gridPrecisionChanged);

    QVERIFY(!grid.setGridPrecision(3));
    QVERIFY(!grid.setGridPrecision(0));
    QVERIFY(!grid.setGridPrecision(8));
    QCOMPARE(grid.gridPrecision(), 1);
    QCOMPARE(spy.count(), 0);

    QVERIFY(grid.setGridPrecision(4));
    QCOMPARE(spy.count(), 1);
    QVERIFY(grid.setGridPrecision(4));  // unchanged: accepted, no signal
    QCOMPARE(spy.count(), 1);

    const QJsonObject json = grid.toJson();
    QCOMPARE(json.value("gridPrecision").toInt(), 4);

    DashboardGrid loaded;
    QSignalSpy loadedSpy(&loaded, &DashboardGrid::gridPrecisionChanged);
    loaded.fromJson(json);
    QCOMPARE(loaded.gridPrecision(), 4);
    QCOMPARE(loadedSpy.count(), 1);

    // A workspace saved before the setting existed, or with a bad value,
    // loads at the standard grid.
    QJsonObject legacy = json;
    legacy.remove("gridPrecision");
    loaded.fromJson(legacy);
    QCOMPARE(loaded.gridPrecision(), 1);
    legacy["gridPrecision"] = 3;
    loaded.fromJson(legacy);
    QCOMPARE(loaded.gridPrecision(), 1);
}

void TestDashboardGrid::dragSnapsToFinerLinesAtHigherPrecision() {
    DashboardGrid grid;
    // Same 8px-per-cell setup as dragMovesAndSnapsToNearestGridCell: at 2x a
    // snap line every 4px.
    grid.resize(496, 336);
    grid.setEditMode(true);
    grid.setGridPrecision(2);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");
    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell != nullptr);

    const QPoint headerPoint(80, 10);
    const QPoint dragged = headerPoint + QPoint(27, 13);  // 6.75 / 3.25 half-cells
    QTest::mousePress(cell, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QTest::mouseMove(cell, dragged);
    QTest::mouseRelease(cell, Qt::LeftButton, Qt::NoModifier, dragged);

    const QJsonObject item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("x").toDouble(), 3.5 / 60.0);
    QCOMPARE(largeGeometry(item).value("y").toDouble(), 1.5 / 40.0);
}

void TestDashboardGrid::loweringPrecisionNeverMovesWidgets() {
    DashboardGrid grid;
    grid.setGridPrecision(4);
    grid.addItem("dummy_line");
    QJsonObject json = grid.toJson();
    QJsonArray items = json.value("items").toArray();
    QJsonObject item = items.at(0).toObject();
    QJsonObject layouts = item.value("layouts").toObject();
    QJsonObject large = layouts.value("large").toObject();
    // On a quarter-cell line, as a 4x drag leaves it.
    large["x"] = 3.25 / 60.0;
    large["y"] = 2.75 / 40.0;
    layouts["large"] = large;
    item["layouts"] = layouts;
    items[0] = item;
    json["items"] = items;
    grid.fromJson(json);

    // Back to 1x, saved and reopened: the widget stays exactly where it was.
    QVERIFY(grid.setGridPrecision(1));
    DashboardGrid reopened;
    reopened.fromJson(grid.toJson());
    QCOMPARE(reopened.gridPrecision(), 1);
    const QJsonObject after =
        largeGeometry(reopened.toJson().value("items").toArray().first().toObject());
    QCOMPARE(after.value("x").toDouble(), 3.25 / 60.0);
    QCOMPARE(after.value("y").toDouble(), 2.75 / 40.0);
}

void TestDashboardGrid::dragOntoAnotherItemIsNowAllowed() {
    DashboardGrid grid;
    // 1200x800, edit mode gutter is 0 (see gutter()) -- both dimensions are
    // exact multiples of kGridColumns/kGridRows (60/40), i.e. exactly 20px
    // per grid cell in both dimensions, so the pixel delta below maps to a
    // whole-cell fraction with zero rounding ambiguity.
    grid.resize(1200, 800);
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");  // default size 16/60 x 12/40, auto-placed at (0,0)
    grid.addItem("dummy_bar");   // auto-placed in the first free slot -- next to the first item, at
                                 // (16/60, 0)
    const QString secondId = grid.selectedItemId();

    QJsonObject secondBefore = grid.toJson().value("items").toArray().at(1).toObject();
    QCOMPARE(largeGeometry(secondBefore).value("x").toDouble(), 16.0 / 60.0);

    DashboardCell* secondCell = nullptr;
    for (DashboardCell* cell : grid.findChildren<DashboardCell*>()) {
        if (cell->itemId() == secondId) {
            secondCell = cell;
            break;
        }
    }
    QVERIFY(secondCell != nullptr);

    const QPoint headerPoint(50, 10);  // inside the second item's header strip
    // -320px = -16 grid columns at 20px/column -- lands the second item
    // exactly on top of the first. Before overlap was allowed, this would
    // have been rejected on release and snapped back to (16/60, 0).
    const QPoint dragged = headerPoint + QPoint(-320, 0);

    QTest::mousePress(secondCell, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QTest::mouseMove(secondCell, dragged);
    QTest::mouseRelease(secondCell, Qt::LeftButton, Qt::NoModifier, dragged);

    const QJsonObject firstItem = grid.toJson().value("items").toArray().at(0).toObject();
    const QJsonObject secondAfter = grid.toJson().value("items").toArray().at(1).toObject();
    QCOMPARE(largeGeometry(secondAfter).value("x").toDouble(),
             largeGeometry(firstItem).value("x").toDouble());
    QCOMPARE(largeGeometry(secondAfter).value("y").toDouble(),
             largeGeometry(firstItem).value("y").toDouble());
}

void TestDashboardGrid::resizeChangesGeometryWithUndo() {
    DashboardGrid grid;
    grid.resize(496, 336);  // same 480x320 usable / 8px-per-cell setup as the move test above
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");  // default size 16/60 x 12/40 => 128x96px

    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell != nullptr);

    // Bottom-right corner grip (14px hit area -- see kGripSize in dashboardcell.cpp).
    const QPoint gripPoint(123, 91);
    const QPoint dragged = gripPoint + QPoint(16, 8);  // +2 columns, +1 row

    QTest::mousePress(cell, Qt::LeftButton, Qt::NoModifier, gripPoint);
    QTest::mouseMove(cell, dragged);
    QTest::mouseRelease(cell, Qt::LeftButton, Qt::NoModifier, dragged);

    QJsonObject item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("width").toDouble(), 18.0 / 60.0);
    QCOMPARE(largeGeometry(item).value("height").toDouble(), 13.0 / 40.0);

    grid.undoStack()->undo();
    item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("width").toDouble(), 16.0 / 60.0);
    QCOMPARE(largeGeometry(item).value("height").toDouble(), 12.0 / 40.0);
}

void TestDashboardGrid::resizeClampsToMinimumSize() {
    DashboardGrid grid;
    grid.resize(496, 336);
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");
    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell != nullptr);

    const QPoint gripPoint(123, 91);
    // Drag the corner far past the item's own top-left -- width/height must
    // clamp to the minimum instead of going to zero or negative.
    const QPoint dragged(1, 1);

    QTest::mousePress(cell, Qt::LeftButton, Qt::NoModifier, gripPoint);
    QTest::mouseMove(cell, dragged);
    QTest::mouseRelease(cell, Qt::LeftButton, Qt::NoModifier, dragged);

    const QJsonObject item = grid.toJson().value("items").toArray().first().toObject();
    QCOMPARE(largeGeometry(item).value("width").toDouble(), 5.0 / 60.0);   // kMinItemWidth
    QCOMPARE(largeGeometry(item).value("height").toDouble(), 5.0 / 40.0);  // kMinItemHeight
}

void TestDashboardGrid::cellHasIdleBorderAndSelectedBorderOverlaysIt() {
    ThemeManager& themes = ThemeManager::instance();
    struct RestoreTheme {
        QString id;
        ~RestoreTheme() {
            ThemeManager::instance().setTheme(id);
        }
    } restoreTheme{themes.currentTheme().id};

    for (const QString& themeId : {QString("dark"), QString("light")}) {
        themes.setTheme(themeId);
        const QColor idleBorder = themes.currentTheme().border;
        const QColor selectedBorder = themes.currentTheme().accent;
        const QColor contentColor = QColor::fromRgb(kContentColor);

        // Headered kinds (chart/gauge/serial monitor) always show the idle
        // outline; headerless controls (push button/toggle/slider,
        // widgets/controlwidgets.cpp) skip it so they keep reading as bare
        // controls rather than cards (see BorderOverlay::paintEvent in
        // dashboard/dashboardcell.cpp). Both still pick up the accent
        // selection outline.
        for (const bool wantsHeader : {true, false}) {
            auto* content = new SolidContentWidget(wantsHeader);
            DashboardCell cell("test", "solid", "Solid", content);
            cell.resize(80, 60);
            cell.show();
            QCoreApplication::processEvents();

            QImage rendered(cell.size(), QImage::Format_ARGB32_Premultiplied);
            rendered.fill(Qt::transparent);
            cell.render(&rendered);

            // Sampled on the left edge at mid-height so it lands in the body
            // regardless of whether a header strip is reserved above it.
            const QColor idleEdge = rendered.pixelColor(0, cell.height() / 2);
            if (wantsHeader) {
                // The token itself is translucent (see "Border contrast" in
                // docs/VISUAL_IDENTITY.md), so the rendered pixel is a
                // composite over the content, not the raw token color.
                const QColor expectedIdleEdge = blendOver(idleBorder, contentColor);
                QVERIFY2(colorDistance(idleEdge, expectedIdleEdge) < 8 &&
                             colorDistance(idleEdge, contentColor) > 8,
                         qPrintable(QString("theme=%1 idle-edge=%2 expected=%3 content=%4")
                                        .arg(themeId, idleEdge.name(QColor::HexArgb),
                                             expectedIdleEdge.name(QColor::HexArgb),
                                             contentColor.name(QColor::HexArgb))));
            } else {
                QVERIFY2(colorDistance(idleEdge, contentColor) < 8,
                         qPrintable(QString("theme=%1 headerless-idle-edge=%2 content=%3")
                                        .arg(themeId, idleEdge.name(QColor::HexArgb),
                                             contentColor.name(QColor::HexArgb))));
            }

            cell.setEditMode(true);
            cell.setSelected(true);
            QTest::qWait(180);  // selection outline animation is 150ms

            rendered.fill(Qt::transparent);
            cell.render(&rendered);
            // Selection overlays a distinct accent outline on top of
            // whatever idle state (border or none) came before.
            const QColor selectedEdge = rendered.pixelColor(0, cell.height() / 2);
            QVERIFY2(
                colorDistance(selectedEdge, selectedBorder) <
                    colorDistance(selectedEdge, contentColor),
                qPrintable(QString("theme=%1 wantsHeader=%2 selected-edge=%3 accent=%4 content=%5")
                               .arg(themeId, wantsHeader ? "true" : "false",
                                    selectedEdge.name(QColor::HexArgb),
                                    selectedBorder.name(QColor::HexArgb),
                                    contentColor.name(QColor::HexArgb))));
        }
    }
}

void TestDashboardGrid::squareCornerPatchesDoNotCreateHoles() {
    const QPainterPath path =
        traceview::partiallyRoundedRect(QRectF(0, 0, 80, 60), 12.0, false, true, true, true);

    // Both points belong to a deliberately square top-left corner. With the
    // default OddEvenFill, the second point sits in the overlap between the
    // rounded base and square patch and becomes a visible radius-sized hole.
    QVERIFY(path.contains(QPointF(1, 1)));
    QVERIFY(path.contains(QPointF(8, 8)));
}

namespace {
QStringList layerIds(const DashboardGrid& grid) {
    QStringList ids;
    for (const DashboardLayerEntry& entry : grid.layerEntries()) {
        ids << entry.id;
    }
    return ids;
}
}  // namespace

void TestDashboardGrid::zOrderActionsReorderStackAndAreUndoable() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString idA = grid.selectedItemId();
    grid.addItem("dummy_bar");
    const QString idB = grid.selectedItemId();
    grid.addItem("dummy_gauge");
    const QString idC = grid.selectedItemId();
    grid.undoStack()
        ->clear();  // isolate the z-order commands below from the 3 AddWidgetCommands above

    QCOMPARE(layerIds(grid), QStringList({idA, idB, idC}));  // back-to-front, creation order

    grid.selectItem(idA);
    grid.sendSelectedToBack();  // no-op: idA is already at the back
    QCOMPARE(grid.undoStack()->count(), 0);

    grid.selectItem(idB);
    grid.sendSelectedBackward();  // swaps with idA, one step
    QCOMPARE(layerIds(grid), QStringList({idB, idA, idC}));
    QCOMPARE(grid.undoStack()->count(), 1);

    grid.undoStack()->undo();
    QCOMPARE(layerIds(grid), QStringList({idA, idB, idC}));
    grid.undoStack()->redo();
    QCOMPARE(layerIds(grid), QStringList({idB, idA, idC}));

    grid.selectItem(idB);
    grid.bringSelectedToFront();
    QCOMPARE(layerIds(grid), QStringList({idA, idC, idB}));

    grid.selectItem(idA);
    grid.bringSelectedForward();
    QCOMPARE(layerIds(grid), QStringList({idC, idA, idB}));
}

void TestDashboardGrid::selectionDoesNotChangePersistedZOrder() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString idA = grid.selectedItemId();
    grid.addItem("dummy_bar");
    const QString idB = grid.selectedItemId();

    const QStringList before = layerIds(grid);

    grid.selectItem(idA);  // temporarily raises idA on screen -- the model order must not change
    QCOMPARE(layerIds(grid), before);

    grid.selectItem(QString());  // deselect -- idA returns to its own layer
    QCOMPARE(layerIds(grid), before);

    grid.selectItem(idB);
    QCOMPARE(layerIds(grid), before);
}

void TestDashboardGrid::ctrlClickTogglesSelectionAndWholeGroupAsUnit() {
    DashboardGrid grid;
    grid.resize(496, 336);
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");
    const QString idA = grid.selectedItemId();
    grid.addItem("dummy_bar");  // auto-selected after addItem()
    const QString idB = grid.selectedItemId();

    DashboardCell* cellA = nullptr;
    DashboardCell* cellB = nullptr;
    for (DashboardCell* cell : grid.findChildren<DashboardCell*>()) {
        if (cell->itemId() == idA)
            cellA = cell;
        if (cell->itemId() == idB)
            cellB = cell;
    }
    QVERIFY(cellA && cellB);
    const QPoint headerPoint(10, 10);

    // idB is selected; Ctrl-clicking unselected idA adds it to the selection.
    QTest::mouseClick(cellA, Qt::LeftButton, Qt::ControlModifier, headerPoint);
    QCOMPARE(grid.selectedCount(), 2);
    QVERIFY(grid.selectedItemIds().contains(idA));
    QVERIFY(grid.selectedItemIds().contains(idB));

    // Ctrl-clicking the now-selected idA again removes just it.
    QTest::mouseClick(cellA, Qt::LeftButton, Qt::ControlModifier, headerPoint);
    QCOMPARE(grid.selectedCount(), 1);
    QVERIFY(grid.selectedItemIds().contains(idB));

    // Reselect both, group them, then confirm a group always acts as one unit.
    QTest::mouseClick(cellA, Qt::LeftButton, Qt::ControlModifier, headerPoint);
    QCOMPARE(grid.selectedCount(), 2);
    grid.groupSelected();

    grid.selectItem(QString());
    QCOMPARE(grid.selectedCount(), 0);
    grid.selectItem(idA);  // clicking one grouped member selects the whole group
    QCOMPARE(grid.selectedCount(), 2);

    // Ctrl-clicking idB (already selected, as part of the group) must toggle
    // the WHOLE group off, not just idB.
    QTest::mouseClick(cellB, Qt::LeftButton, Qt::ControlModifier, headerPoint);
    QCOMPARE(grid.selectedCount(), 0);
}

void TestDashboardGrid::rubberBandSelectsAndDragsMultipleItemsRigidly() {
    DashboardGrid grid;
    // Same 8px-per-cell setup as dragMovesAndSnapsToNearestGridCell above.
    grid.resize(496, 336);
    grid.setEditMode(true);
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    grid.addItem("dummy_line");  // auto-placed at (0,0)
    const QString idA = grid.selectedItemId();
    grid.addItem("dummy_bar");  // auto-placed next to idA, at (16/60, 0)
    const QString idB = grid.selectedItemId();
    grid.selectItem(QString());
    QCOMPARE(grid.selectedCount(), 0);

    // A rubber-band drag over empty canvas that encloses both items' slots.
    // Coordinates are delivered straight to the grid widget (bypassing real
    // child hit-testing, same as every other QTest::mousePress in this file
    // that targets a widget directly), so they don't need to dodge the cells.
    QTest::mousePress(&grid, Qt::LeftButton, Qt::NoModifier, QPoint(0, 130));
    QTest::mouseMove(&grid, QPoint(300, 0));
    QTest::mouseRelease(&grid, Qt::LeftButton, Qt::NoModifier, QPoint(300, 0));

    QCOMPARE(grid.selectedCount(), 2);
    QVERIFY(grid.selectedItemIds().contains(idA));
    QVERIFY(grid.selectedItemIds().contains(idB));

    DashboardCell* cellA = nullptr;
    for (DashboardCell* cell : grid.findChildren<DashboardCell*>()) {
        if (cell->itemId() == idA) {
            cellA = cell;
            break;
        }
    }
    QVERIFY(cellA);

    QJsonObject beforeA, beforeB;
    for (const QJsonValue& v : grid.toJson().value("items").toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value("id").toString() == idA)
            beforeA = o;
        if (o.value("id").toString() == idB)
            beforeB = o;
    }

    const int commandCountBeforeDrag = grid.undoStack()->count();

    // Drag the already-selected pair together via cellA's header.
    const QPoint headerPoint(10, 10);
    const QPoint dragged = headerPoint + QPoint(0, 40);
    QTest::mousePress(cellA, Qt::LeftButton, Qt::NoModifier, headerPoint);
    QTest::mouseMove(cellA, dragged);
    QTest::mouseRelease(cellA, Qt::LeftButton, Qt::NoModifier, dragged);

    // One MoveWidgetsCommand covers the whole drag, not one per item.
    QCOMPARE(grid.undoStack()->count(), commandCountBeforeDrag + 1);

    QJsonObject afterA, afterB;
    for (const QJsonValue& v : grid.toJson().value("items").toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value("id").toString() == idA)
            afterA = o;
        if (o.value("id").toString() == idB)
            afterB = o;
    }

    QVERIFY(largeGeometry(afterA).value("y").toDouble() >
            largeGeometry(beforeA).value("y").toDouble());
    // Rigid: both items moved by exactly the same offset.
    QCOMPARE(
        largeGeometry(afterA).value("y").toDouble() - largeGeometry(beforeA).value("y").toDouble(),
        largeGeometry(afterB).value("y").toDouble() - largeGeometry(beforeB).value("y").toDouble());
    QCOMPARE(largeGeometry(afterA).value("x").toDouble(),
             largeGeometry(beforeA).value("x").toDouble());
    QCOMPARE(largeGeometry(afterB).value("x").toDouble(),
             largeGeometry(beforeB).value("x").toDouble());

    grid.undoStack()->undo();
    for (const QJsonValue& v : grid.toJson().value("items").toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value("id").toString() == idA)
            QCOMPARE(o, beforeA);
        if (o.value("id").toString() == idB)
            QCOMPARE(o, beforeB);
    }
}

void TestDashboardGrid::groupAndUngroupAreUndoable() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString idA = grid.selectedItemId();
    grid.addItem("dummy_bar");
    const QString idB = grid.selectedItemId();
    grid.selectItems({idA, idB}, /*add=*/false);
    QCOMPARE(grid.selectedCount(), 2);
    grid.undoStack()->clear();  // isolate group/ungroup from the 2 AddWidgetCommands above

    QVERIFY(!grid.selectionHasGroup());
    grid.groupSelected();
    QVERIFY(grid.selectionHasGroup());
    QCOMPARE(grid.undoStack()->count(), 1);

    // Selecting just one member now selects the whole group.
    grid.selectItem(QString());
    grid.selectItem(idA);
    QCOMPARE(grid.selectedCount(), 2);
    QVERIFY(grid.selectedItemIds().contains(idB));

    grid.undoStack()->undo();
    grid.selectItem(idA);
    QCOMPARE(grid.selectedCount(), 1);  // no longer grouped

    grid.undoStack()->redo();
    grid.selectItem(idA);
    QCOMPARE(grid.selectedCount(), 2);

    grid.ungroupSelected();
    QVERIFY(!grid.selectionHasGroup());
    QCOMPARE(grid.undoStack()->count(), 2);
    grid.selectItem(QString());
    grid.selectItem(idA);
    QCOMPARE(grid.selectedCount(), 1);

    grid.undoStack()->undo();  // undoes the ungroup -- group restored
    grid.selectItem(idA);
    QCOMPARE(grid.selectedCount(), 2);
    QVERIFY(grid.selectionHasGroup());
}

void TestDashboardGrid::removeSelectedRemovesWholeMultiSelectionWithUndo() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString idA = grid.selectedItemId();
    grid.addItem("dummy_bar");
    const QString idB = grid.selectedItemId();
    grid.addItem("dummy_gauge");
    const QString idC = grid.selectedItemId();
    grid.selectItems({idA, idB}, /*add=*/false);
    QCOMPARE(grid.selectedCount(), 2);
    grid.undoStack()->clear();  // isolate the remove from the 3 AddWidgetCommands above

    grid.removeSelected();
    QCOMPARE(grid.undoStack()->count(), 1);  // one RemoveWidgetsCommand for both, not two
    QCOMPARE(grid.toJson().value("items").toArray().size(), 1);  // only idC remains
    QCOMPARE(grid.toJson().value("items").toArray().first().toObject().value("id").toString(), idC);

    grid.undoStack()->undo();
    QCOMPARE(grid.toJson().value("items").toArray().size(), 3);
    // Undo restores the whole removed multi-selection, not just one of them.
    QCOMPARE(grid.selectedCount(), 2);
    QVERIFY(grid.selectedItemIds().contains(idA));
    QVERIFY(grid.selectedItemIds().contains(idB));

    grid.undoStack()->redo();
    QCOMPARE(grid.toJson().value("items").toArray().size(), 1);
}

}  // namespace

void TestDashboardGrid::insertItemKeepsGivenFieldsAndFillsMissingLayouts() {
    DashboardGrid grid;
    DashboardItem item;
    item.id = "ignored";
    item.typeId = "dummy_gauge";
    item.name = "Speed";
    item.key = "speed";
    item.config = QJsonObject{{"min", 0}, {"max", 10}};
    item.geometry(DashboardBreakpoint::Large) = {0.5, 0.25, 0.25, 0.5};

    const QString id = grid.insertItem(item);
    QVERIFY(!id.isEmpty());
    QVERIFY(id != "ignored");
    QCOMPARE(grid.undoStack()->count(), 1);
    QVERIFY(grid.selectedItemId().isEmpty());
    const DashboardItem* added = grid.findItem(id);
    QVERIFY(added);
    QCOMPARE(added->name, QString("Speed"));
    QCOMPARE(added->key, QString("speed"));
    QCOMPARE(added->config.value("max").toInt(), 10);
    QCOMPARE(added->geometry(DashboardBreakpoint::Large).x, 0.5);
    // Small had no size given, so it got that layout's default footprint.
    QVERIFY(added->geometry(DashboardBreakpoint::Small).width > 0.0);
    QVERIFY(added->geometry(DashboardBreakpoint::Small).height > 0.0);
}

void TestDashboardGrid::insertItemRejectsUnknownTypeAndTakenKey() {
    DashboardGrid grid;
    DashboardItem item;
    item.typeId = "does_not_exist";
    QString error;
    QVERIFY(grid.insertItem(item, &error).isEmpty());
    QVERIFY(!error.isEmpty());

    item.typeId = "dummy_line";
    item.key = "k";
    QVERIFY(!grid.insertItem(item).isEmpty());
    error.clear();
    QVERIFY(grid.insertItem(item, &error).isEmpty());
    QVERIFY(!error.isEmpty());
    QCOMPARE(grid.items().size(), 1);
}

void TestDashboardGrid::itemAddressedEditsAreUndoableAndLeaveSelectionAlone() {
    DashboardGrid grid;
    grid.addItem("dummy_line");
    const QString selected = grid.selectedItemId();
    DashboardItem item;
    item.typeId = "dummy_line";
    const QString id = grid.insertItem(item);
    grid.undoStack()->clear();

    QVERIFY(grid.renameItem(id, "Renamed"));
    QVERIFY(grid.setItemKey(id, "key"));
    QVERIFY(!grid.setItemKey(selected, "key"));
    QVERIFY(grid.setItemConfig(id, QJsonObject{{"topicId", "0x0101"}}));
    QVERIFY(grid.changeItemType(id, "dummy_bar"));
    QVERIFY(!grid.changeItemType(id, "does_not_exist"));
    QVERIFY(!grid.renameItem("missing", "x"));
    QCOMPARE(grid.selectedItemId(), selected);
    QCOMPARE(grid.undoStack()->count(), 4);
    QCOMPARE(grid.findItem(id)->typeId, QString("dummy_bar"));

    while (grid.undoStack()->canUndo()) {
        grid.undoStack()->undo();
    }
    QCOMPARE(grid.findItem(id)->name, QString());
    QCOMPARE(grid.findItem(id)->key, QString());
    QCOMPARE(grid.findItem(id)->typeId, QString("dummy_line"));

    QCOMPARE(grid.removeItems({id, selected, "missing"}), 2);
    QVERIFY(grid.items().isEmpty());
    grid.undoStack()->undo();
    QCOMPARE(grid.items().size(), 2);
}

void TestDashboardGrid::setItemGeometryRejectsOffCanvas() {
    DashboardGrid grid;
    DashboardItem item;
    item.typeId = "dummy_line";
    const QString id = grid.insertItem(item);
    grid.undoStack()->clear();

    QString error;
    QVERIFY(
        !grid.setItemGeometry(id, DashboardBreakpoint::Large, QRectF(0.8, 0, 0.4, 0.5), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!grid.setItemGeometry(id, DashboardBreakpoint::Large, QRectF(0, 0, 0, 0.5)));
    QCOMPARE(grid.undoStack()->count(), 0);

    QVERIFY(grid.setItemGeometry(id, DashboardBreakpoint::Large, QRectF(0.5, 0.5, 0.5, 0.5)));
    QCOMPARE(grid.findItem(id)->geometry(DashboardBreakpoint::Large).x, 0.5);
    QCOMPARE(grid.undoStack()->count(), 1);
    QCOMPARE(DashboardGrid::gridColumns(DashboardBreakpoint::Large), 60);
}

// A project from a newer TraceView can hold widget types this one doesn't
// have: they aren't shown, but saving must not lose them.
void TestDashboardGrid::widgetsOfUnknownTypesSurviveLoadAndSave() {
    const auto known = [](const QString& id) {
        return QJsonObject{{"id", id}, {"type", "dummy_line"}, {"x", 0.0},
                           {"y", 0.0}, {"width", 0.5},         {"height", 0.5}};
    };
    const auto unknown = [](const QString& id) {
        return QJsonObject{{"id", id},
                           {"type", "hologram"},
                           {"config", QJsonObject{{"depth", 3}}},
                           {"fromTheFuture", QJsonArray{1, 2}},
                           {"layouts", QJsonObject{{"huge", QJsonObject{{"x", 0.123}}}}}};
    };
    const auto ids = [](const QJsonObject& json) {
        QStringList result;
        for (const QJsonValue& item : json.value("items").toArray()) {
            result << item.toObject().value("id").toString();
        }
        return result;
    };

    DashboardGrid grid;
    grid.fromJson({{"verticalUnit", "page"},
                   {"items", QJsonArray{unknown("u1"), known("a"), unknown("u2"), unknown("u3"),
                                        known("b"), unknown("u4")}}});
    QCOMPARE(grid.items().size(), 2);  // only what can be shown
    QJsonObject saved = grid.toJson();
    QCOMPARE(ids(saved), QStringList({"u1", "a", "u2", "u3", "b", "u4"}));
    QCOMPARE(saved.value("items").toArray().at(2).toObject(), unknown("u2"));

    // Through another load, and with the known ones edited around them.
    DashboardGrid again;
    again.fromJson(saved);
    QCOMPARE(again.toJson(), saved);
    QCOMPARE(again.removeItems({"a", "b"}), 2);
    QCOMPARE(ids(again.toJson()), QStringList({"u1", "u2", "u3", "u4"}));
    again.undoStack()->undo();
    QCOMPARE(ids(again.toJson()).size(), 6);

    // They belong to the dashboard they came with.
    again.fromJson({});
    QVERIFY(ids(again.toJson()).isEmpty());
}

namespace {
// Presses the header gear of the grid's only cell (Run mode).
void pressGear(DashboardGrid& grid) {
    auto* cell = grid.findChild<DashboardCell*>();
    QVERIFY(cell);
    const int header = ThemeManager::instance().currentDensity().headerHeight;
    QTest::mouseClick(cell, Qt::LeftButton, {}, QPoint(cell->width() - 13, header / 2));
}
}  // namespace

// The dashboard can be replaced while a gear menu is open (the AI assistant
// switching workspace, for one): the menu goes with its cell.
void TestDashboardGrid::openGearMenuSurvivesItsWidgetGoingAway() {
    DashboardGrid grid;
    grid.resize(1000, 700);
    grid.addItem("dummy_line");
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    bool wasOpen = false;
    QTimer::singleShot(100, &grid, [&] {
        wasOpen = QApplication::activePopupWidget() != nullptr;
        grid.fromJson({});
    });
    pressGear(grid);
    QTest::qWait(250);
    QVERIFY(wasOpen);
    QVERIFY(!QApplication::activePopupWidget());
    QVERIFY(grid.items().isEmpty());
}

void TestDashboardGrid::gearMenuAppliesOptionsAndGoesAwayWhenClosed() {
    DashboardGrid grid;
    grid.resize(1000, 700);
    grid.addItem("dummy_line");
    const QString id = grid.items().first().id;
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));

    QPointer<QWidget> menu;
    bool checkedAfter = false;
    bool stillOpen = false;
    QTimer::singleShot(100, &grid, [&] {
        menu = QApplication::activePopupWidget();
        if (!menu) {
            return;
        }
        for (QAction* action : menu->actions()) {
            if (action->isCheckable()) {
                const bool before = action->isChecked();
                action->trigger();
                checkedAfter = action->isChecked() != before;
                break;
            }
        }
        stillOpen = menu && menu->isVisible();
        menu->close();
    });
    pressGear(grid);
    QTest::qWait(250);
    QVERIFY(checkedAfter);
    QVERIFY(stillOpen);
    QVERIFY(grid.findItem(id)->config.contains("view"));
    QCOMPARE(grid.undoStack()->undoText(), QString("Set Widget Config"));
    QVERIFY(!menu);
}

namespace {
// The cells' order on screen, back to front (Qt keeps siblings in that order).
QStringList stackedIds(const DashboardGrid& grid) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // replaced cells
    QStringList ids;
    for (QObject* child : grid.children()) {
        auto* cell = qobject_cast<DashboardCell*>(child);
        if (cell && !cell->isHidden() && grid.findItem(cell->itemId())) {
            ids << cell->itemId();
        }
    }
    return ids;
}
}  // namespace

void TestDashboardGrid::undoingARemoveRestoresTheLayer() {
    DashboardGrid grid;
    for (const char* type : {"dummy_gauge", "led", "dummy_bar", "slider"}) {
        grid.addItem(type);
    }
    grid.selectItem({});
    const QStringList original = layerIds(grid);
    const QString a = original[0];
    const QString b = original[1];
    grid.undoStack()->clear();

    // One widget from the back: behind the others again, not over them.
    grid.removeItems({a});
    grid.undoStack()->undo();
    grid.selectItem({});
    QCOMPARE(layerIds(grid), original);
    QCOMPARE(stackedIds(grid), original);

    // Several at once, not neighbours.
    grid.removeItems({a, original[2]});
    grid.undoStack()->undo();
    grid.selectItem({});
    QCOMPARE(layerIds(grid), original);
    QCOMPARE(stackedIds(grid), original);
    grid.undoStack()->redo();
    QCOMPARE(layerIds(grid), QStringList({b, original[3]}));
    grid.undoStack()->undo();
    grid.undoStack()->clear();

    // The layer commands before it find the order they were recorded in.
    grid.selectItem(a);
    grid.bringSelectedToFront();
    grid.removeItems({b});
    grid.undoStack()->undo();
    grid.undoStack()->undo();
    QCOMPARE(layerIds(grid), original);
}

void TestDashboardGrid::changingATypeKeepsTheLayerOnScreen() {
    DashboardGrid grid;
    for (const char* type : {"dummy_gauge", "led", "slider"}) {
        grid.addItem(type);
    }
    grid.selectItem({});
    const QStringList original = layerIds(grid);
    QVERIFY(grid.changeItemType(original[0], "dummy_bar"));
    QCOMPARE(stackedIds(grid), original);
    grid.undoStack()->undo();
    QCOMPARE(stackedIds(grid), original);
}

void TestDashboardGrid::undoNeverLeavesAWidgetBelowTheCanvas() {
    constexpr DashboardBreakpoint kSmall = DashboardBreakpoint::Small;
    DashboardGrid grid;
    grid.setBreakpoint(kSmall);
    grid.addItem("led");
    const QString id = grid.items().first().id;
    for (int i = 0; i < 5; ++i) {
        grid.growCanvasHeight();
    }
    QVERIFY(grid.setItemGeometry(id, kSmall, QRectF(0, 1.5, 0.5, 0.25)));
    QVERIFY(grid.setItemGeometry(id, kSmall, QRectF(0, 0, 0.5, 0.25)));
    while (grid.canvasHeightMultiplier(kSmall) > 0.0) {
        grid.shrinkCanvasHeight();
    }
    // Undone from another layout too: the canvas is the recorded one's.
    grid.setBreakpoint(DashboardBreakpoint::Medium);

    const auto fits = [&] {
        const DashboardItem* item = grid.findItem(id);
        return !item || item->geometry(kSmall).y + item->geometry(kSmall).height <=
                            grid.canvasPages(kSmall) + 1e-6;
    };
    while (grid.undoStack()->canUndo()) {
        grid.undoStack()->undo();
        QVERIFY(fits());
    }
    while (grid.undoStack()->canRedo()) {
        grid.undoStack()->redo();
        QVERIFY(fits());
    }
    QCOMPARE(grid.canvasHeightMultiplier(kSmall), 0.0);
    QCOMPARE(grid.canvasHeightMultiplier(DashboardBreakpoint::Medium), 0.0);
}

void TestDashboardGrid::pasteStaysInsideEveryLayoutsCanvas() {
    // A widget on the third page of a tall phone canvas, and one taller than
    // a page, pasted into a workspace whose canvas is one page.
    for (const QRectF& small : {QRectF(0, 1.5, 0.5, 0.25), QRectF(0, 0, 1.0, 1.6)}) {
        DashboardGrid source;
        source.setBreakpoint(DashboardBreakpoint::Small);
        source.addItem("led");
        const QString id = source.items().first().id;
        for (int i = 0; i < 5; ++i) {
            source.growCanvasHeight();
        }
        QVERIFY(source.setItemGeometry(id, DashboardBreakpoint::Small, small));
        source.selectItem(id);
        source.copySelected();

        for (const DashboardBreakpoint shown :
             {DashboardBreakpoint::Large, DashboardBreakpoint::Small}) {
            DashboardGrid target;
            target.setBreakpoint(shown);
            target.pasteItem();
            QCOMPARE(target.items().size(), 1);
            for (const DashboardBreakpoint breakpoint :
                 {DashboardBreakpoint::Small, DashboardBreakpoint::Medium,
                  DashboardBreakpoint::Large}) {
                const DashboardItem::Geometry g = target.items().first().geometry(breakpoint);
                QVERIFY(g.width > 0.0 && g.height > 0.0);
                QVERIFY(g.x >= 0.0 && g.x + g.width <= 1.0 + 1e-6);
                QVERIFY(g.y >= 0.0);
                QVERIFY(g.y + g.height <= target.canvasPages(breakpoint) + 1e-6);
            }
            // The same after a save and load: nothing had to be moved back.
            DashboardGrid reloaded;
            reloaded.fromJson(target.toJson());
            const DashboardItem::Geometry saved =
                target.items().first().geometry(DashboardBreakpoint::Small);
            const DashboardItem::Geometry loaded =
                reloaded.items().first().geometry(DashboardBreakpoint::Small);
            QVERIFY(qAbs(saved.y - loaded.y) < 1e-6);
            QVERIFY(qAbs(saved.height - loaded.height) < 1e-6);
        }
    }
}

// A hand-merged project can hold the same id twice.
void TestDashboardGrid::repeatedItemIdsAreToldApart() {
    const auto item = [](const QString& id, const QString& key, double x) {
        return QJsonObject{{"id", id}, {"type", "led"}, {"key", key},    {"x", x},
                           {"y", 0.0}, {"width", 0.25}, {"height", 0.25}};
    };
    const QJsonObject json{{"items", QJsonArray{item("a", "k", 0.0), item("b", "", 0.25),
                                                item("a", "k", 0.5), item("a", "", 0.75)}}};
    DashboardGrid grid;
    grid.fromJson(json);
    const QStringList ids = layerIds(grid);
    QCOMPARE(ids.size(), 4);
    QCOMPARE(QSet<QString>(ids.begin(), ids.end()).size(), 4);
    // The first keeps its id and key, so do the ids nobody repeats.
    QCOMPARE(ids[0], QString("a"));
    QCOMPARE(ids[1], QString("b"));
    QCOMPARE(grid.findItem("a")->key, QString("k"));
    QVERIFY(grid.findItem(ids[2])->key.isEmpty());

    // Runtime state and subscriptions go by id: loading the same file again
    // gives the same ones, and so does what it saves.
    DashboardGrid again;
    again.fromJson(json);
    QCOMPARE(layerIds(again), ids);
    again.fromJson(grid.toJson());
    QCOMPARE(layerIds(again), ids);

    // No cell is left behind.
    grid.fromJson({});
    QVERIFY(grid.findChildren<DashboardCell*>().isEmpty());
}

QTEST_MAIN(TestDashboardGrid)
void TestDashboardGrid::printedChartsAreNumberedInReadingOrder() {
    // Four charts in a 2 x 2 grid, listed out of order; all but "c" (lower
    // left) in the Scientific style, which prints them as figures.
    auto chart = [](const QString& id, double x, double y, bool scientific) {
        QJsonObject config;
        if (scientific) {
            config["view"] = QJsonObject{{"style", "scientific"}};
        }
        return QJsonObject{{"id", id},      {"type", "dummy_line"}, {"name", id},
                           {"config", config}, {"x", x},           {"y", y},
                           {"width", 0.5},  {"height", 0.5}};
    };
    DashboardGrid grid;
    grid.resize(1280, 720);
    grid.fromJson(QJsonObject{{"items", QJsonArray{chart("d", 0.5, 0.5, true),
                                                   chart("b", 0.5, 0.0, true),
                                                   chart("c", 0.0, 0.5, false),
                                                   chart("a", 0.0, 0.0, true)}}});
    QCoreApplication::processEvents();

    QHash<QString, int> figures;
    for (DashboardCell* cell : grid.findChildren<DashboardCell*>()) {
        auto* content = dynamic_cast<traceview::StyledChartWidget*>(cell->content());
        QVERIFY(content);
        QCOMPARE(content->printedOnCanvas(), cell->itemId() != QLatin1String("c"));
        figures.insert(cell->itemId(), content->figureNumber());
    }
    QCOMPARE(figures.value("a"), 1);
    QCOMPARE(figures.value("b"), 2);
    QCOMPARE(figures.value("c"), 0);
    QCOMPARE(figures.value("d"), 3);
}

#include "test_dashboardgrid.moc"
