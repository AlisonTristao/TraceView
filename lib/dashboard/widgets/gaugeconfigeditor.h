#pragma once

#include "dashboard/widgetconfigeditor.h"

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace traceview {

// Settings for DummyGaugeWidget: the topic, a range/unit/decimals shared by
// every ring, and a table of rings (field and colour each).
class GaugeConfigEditor : public WidgetConfigEditor {
    Q_OBJECT

public:
    explicit GaugeConfigEditor(QWidget* parent = nullptr);

    void setConfig(const QJsonObject& config) override;
    QJsonObject config() const override;
    void setAvailableDevices(const QVector<DeviceOption>& devices) override;

private:
    // The topic was re-pointed by the user: drops m_topicName and every
    // ring's field name, which named the previous topic's ids.
    void forgetBindingNames();
    // Appends one ring row built from `series` (missing fields fall back to
    // sensible defaults). Safe to call both while setConfig() is rebuilding
    // the whole table and from the "+ Add ring" button.
    void addSeriesRow(const QJsonObject& series);
    // A field was just picked (or typed) in a ring: fills the gauge's shared
    // Unit and Min/Max from that field's catalog entry while they are still
    // untouched -- Unit empty, Min/Max at their initial 0..100 and the field
    // declaring a range. A value the user set is never overwritten, and a
    // field the catalog doesn't know changes nothing. Emits nothing; the
    // caller's own emitChanged() follows.
    void adoptFieldDefaults(int fieldId);
    // Common tail of every field's change handler: no-ops while setConfig()
    // is programmatically repopulating the UI (m_updating), otherwise
    // re-derives config() and emits configChanged().
    void emitChanged();
    // As in ChartConfigEditor. Display only.
    void updateIdentityDisplay();
    // Repopulates every ring row's Field ID combo from the currently bound
    // topic's catalog fields (see resolveCatalogTopicFields()) -- called
    // whenever that topic could have changed: from updateIdentityDisplay()
    // and from addSeriesRow() for a freshly inserted row.
    void refreshSeriesFieldOptions();

    bool m_updating = false;

    QVector<DeviceOption> m_devices;

    // The actual bound identity -- what config()/persistence read, and the
    // only thing updateIdentityDisplay() treats as ground truth. Set from
    // picking a catalog entry (m_topicIdEdit's activated handler) or typing a
    // numeric id by hand (its lineEdit's editingFinished); everything the
    // fields below *show* is derived from these, never the other way around.
    quint32 m_sourceId = 0;
    quint16 m_topicId = 0;
    // The topic's name, and each ring's field name in its field combo's
    // "fieldName" property -- carried through untouched, cleared only when
    // the user re-points what they name. Same contract as
    // ChartConfigEditor::m_topicName.
    QString m_topicName;

    QFormLayout* m_formLayout = nullptr;
    QComboBox* m_deviceCombo = nullptr;
    // Read-only, as in ChartConfigEditor.
    QLineEdit* m_sourceIdEdit = nullptr;
    // Editable: offers the selected device's reported catalog topics as
    // pickable entries (see populateTopicCombo()), showing each one's
    // readable name once picked (or once the catalog resolves an id typed by
    // hand) instead of raw hex -- but still accepts a hand-typed hex/decimal
    // topicId for one the device hasn't reported yet.
    QComboBox* m_topicIdEdit = nullptr;
    QDoubleSpinBox* m_minSpin = nullptr;
    QDoubleSpinBox* m_maxSpin = nullptr;
    QLineEdit* m_unitEdit = nullptr;
    QSpinBox* m_decimalsSpin = nullptr;
    QTableWidget* m_seriesTable = nullptr;
    QPushButton* m_addSeriesButton = nullptr;
};

}  // namespace traceview
