#pragma once

#include "dashboard/widgetconfigeditor.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace traceview {

// Settings of the line and bar charts (dummy_line/dummy_bar): the topic, per
// series its field, name, colour and style, the X axis (samples, or time
// from a fixed sample period, never arrival time), the history kept and the
// Y axis. Encoding and field types come from the schema, not from here.
class ChartConfigEditor : public WidgetConfigEditor {
    Q_OBJECT

public:
    explicit ChartConfigEditor(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    QJsonObject config() const override;
    void setAvailableDevices(const QVector<DeviceOption>& devices) override;

private:
    // Appends one series row built from `series` (missing fields fall back
    // to sensible defaults). Safe to call both while setConfig() is
    // rebuilding the whole table and from the "+ Add series" button.
    void addSeriesRow(const QJsonObject& series);
    // "+ Add all fields": appends one series, bound by field name, for every
    // plottable scalar field of the bound topic that no series plots yet
    // (named after the field, with its catalog unit/range), then
    // applyAxisDefaults(true). Does nothing when the catalog has no such
    // field left to add.
    void addAllFields();
    // Fills the axis settings the user hasn't touched from the series' catalog
    // metadata (unit, declared min/max): the Y axis Unit while it is empty and
    // every series shares one unit, and the Range while it still sits at its
    // untouched Auto/0..100 and every series declares a range (the union of
    // them). `presetFixedRange` also switches the Y axis to Fixed to show that
    // range -- "Add all fields" does, picking a single field leaves the mode
    // alone (Auto already honours declared ranges). More than one distinct unit
    // among the series turns "Automatic axis" on instead, when
    // `presetFixedRange` asks for it. Never overwrites a value the user set.
    void applyAxisDefaults(bool presetFixedRange);
    // Enables "+ Add all fields" only while the bound topic has a plottable
    // field in the catalog.
    void updateAddAllEnabled();
    // Sample Time only makes sense when X Axis is "Time"; Y Min/Max only
    // when Y Axis is "Fixed". Also relabels the X axis Limit field's unit
    // ("pts"/"s") to match the current X Axis mode — it stays visible in
    // both modes, only what it counts changes.
    void updateAxisRowsVisibility();
    // Common tail of every field's change handler: no-ops while setConfig()
    // is programmatically repopulating the UI (m_updating), otherwise
    // re-derives config() and emits configChanged().
    void emitChanged();
    // Shows names for m_sourceId/m_topicId where known, else hex. Display
    // only.
    void updateIdentityDisplay();
    // Repopulates every series row's Field ID combo from the currently bound
    // topic's catalog fields (see resolveCatalogTopicFields()) -- called
    // whenever that topic could have changed: from updateIdentityDisplay()
    // and from addSeriesRow() for a freshly inserted row.
    void refreshSeriesFieldOptions();
    // resolveCatalogTopicFields() for the currently bound topic (m_sourceId/
    // m_topicId against m_devices) -- the same lookup addSeriesRow(),
    // refreshSeriesFieldOptions(), and each series row's Field ID combo
    // handler all need to resolve a field's catalog unit, pulled into one
    // place instead of each repeating the same four-argument call.
    QVector<CatalogTopicField> currentTopicFields() const;
    // The topic was re-pointed by the user: drops m_topicName and every
    // row's field name, which named the previous topic's ids.
    void forgetBindingNames();

    bool m_updating = false;

    QVector<DeviceOption> m_devices;

    // The actual bound identity -- what config()/persistence read, and the
    // only thing updateIdentityDisplay() treats as ground truth. Set from
    // picking a catalog entry (m_topicIdEdit's activated handler) or typing a
    // numeric id by hand (its lineEdit's editingFinished); everything the
    // fields below *show* is derived from these, never the other way around.
    quint32 m_sourceId = 0;
    quint16 m_topicId = 0;
    // The topic's name -- the authoritative half of the binding (see
    // dashboard/bindingresolver.h), carried through untouched and only
    // cleared when the user re-points the topic itself (DashboardGrid's
    // resolver then names it again from the new ids, if the catalog knows
    // them). Each series row carries its field's name the same way, in its
    // field combo's "fieldName" property. A device change keeps both: that
    // is how a chart moves to another device publishing the same topics.
    QString m_topicName;

    QFormLayout* m_formLayout = nullptr;
    QComboBox* m_deviceCombo = nullptr;
    // Read-only: the device owning m_sourceId (resolveSourceLabel()), or hex.
    // Derived from the Topic field, never typed.
    QLineEdit* m_sourceIdEdit = nullptr;
    // Editable: offers the selected device's reported catalog topics as
    // pickable entries (see populateTopicCombo()), showing each one's
    // readable name once picked (or once the catalog resolves an id typed by
    // hand) instead of raw hex -- but still accepts a hand-typed hex/decimal
    // topicId for one the device hasn't reported yet.
    QComboBox* m_topicIdEdit = nullptr;
    QSpinBox* m_countSpin = nullptr;
    QComboBox* m_xAxisModeCombo = nullptr;
    QLabel* m_sampleTimeLabel = nullptr;
    QDoubleSpinBox* m_sampleTimeSpin = nullptr;
    QSpinBox* m_xLimitSpin = nullptr;
    QComboBox* m_yAxisModeCombo = nullptr;
    QHBoxLayout* m_yRangeRow = nullptr;
    QDoubleSpinBox* m_yMinSpin = nullptr;
    QDoubleSpinBox* m_yMaxSpin = nullptr;
    QLineEdit* m_yUnitEdit = nullptr;
    // ChartConfig::autoAxis: one stacked Y axis per unit, so the single-axis
    // rows hide while checked.
    QCheckBox* m_autoAxisCheck = nullptr;
    QSpinBox* m_decimalsSpin = nullptr;
    QCheckBox* m_gridCheck = nullptr;
    QTableWidget* m_seriesTable = nullptr;
    QPushButton* m_addSeriesButton = nullptr;
    QPushButton* m_addAllFieldsButton = nullptr;
};

}  // namespace traceview
