#pragma once

#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QWidget>

#include "telemetry/catalogtopicinfo.h"

class QComboBox;

namespace traceview {

// A device for the editors' Device picker: `id` is stored as "deviceId",
// `name` is shown. Its own type: this library does not depend on devices.
struct DeviceOption {
    QString id;
    QString name;
    // The device's catalog as of the last refresh; empty until known.
    QVector<CatalogTopicInfo> catalogTopics;
    // The source_id this device's data comes from: the robot's peerSourceId
    // for a hub child, else the last HELLO_RESULT's. 0 = unknown. Lets a
    // Source field show a name (resolveSourceLabel()).
    quint32 selfSourceId = 0;
};

// The topic name for typed source/topic ids (hex or decimal) in `deviceId`'s
// catalog, or empty (callers then show the hex).
QString resolveCatalogTopicName(const QVector<DeviceOption>& devices, const QString& deviceId,
                                const QString& sourceIdText, const QString& topicIdText);

// The name of the device whose selfSourceId is `sourceId`, searched across
// all devices (behind a hub, the picked device and the data's source
// differ). Empty if none.
QString resolveSourceLabel(const QVector<DeviceOption>& devices, quint32 sourceId);

// "0x" + `digits` zero-padded uppercase hex, as every id is shown.
QString formatHexId(quint32 value, int digits);

// "(No device)" then one entry per device (id as itemData), keeping the
// selection by id when still listed.
void populateDeviceCombo(QComboBox* combo, const QVector<DeviceOption>& devices);

// One entry per catalog topic (itemData "0xSOURCE|0xTOPIC", see
// decodeTopicComboData()). Keeps the edit text verbatim: an unknown pair
// stays valid across refreshes.
void populateTopicCombo(QComboBox* combo, const QVector<DeviceOption>& devices,
                        const QString& deviceId);

// Splits a "0xSOURCE|0xTOPIC" itemData value (see populateTopicCombo) back
// into its two hex strings. Returns false, leaving both outputs untouched,
// if `itemData` isn't in that shape -- notably for index -1 (no selection).
bool decodeTopicComboData(const QVariant& itemData, QString* sourceIdHexOut,
                          QString* topicIdHexOut);

// As resolveCatalogTopicName(), returning the topic's fields.
QVector<CatalogTopicField> resolveCatalogTopicFields(const QVector<DeviceOption>& devices,
                                                     const QString& deviceId,
                                                     const QString& sourceIdText,
                                                     const QString& topicIdText);

// Whether `field` is one number per sample -- an integer, float, bool or
// enum, not an array (fixed or variable length) -- which is what a chart
// series or gauge ring plots. False for arrays and for a type this build does
// not know. Text and opaque topics declare no fields at all, so they never
// get here. Shared by the editors that offer "every field" or prefill from a
// picked one.
bool isPlottableScalarField(const CatalogTopicField& field);

// One entry per field (itemData = fieldId), keeping the edit text verbatim.
// The bound value lives in the combo's "fieldId" property, never parsed
// from the text.
void populateFieldCombo(QComboBox* combo, const QVector<CatalogTopicField>& fields);

// Re-points a series row's field combo (populateFieldCombo() above) at
// `fieldId`, by hand -- typed or picked. The combo carries the field's NAME
// too, in its "fieldName" property: the authoritative half of the binding
// (see dashboard/bindingresolver.h), written back as the series' "fieldName".
// A different id drops it, since it named the old field; DashboardGrid's
// resolver names the new one from the catalog once the edit lands.
void setBoundFieldId(QComboBox* combo, int fieldId);

// Base class for a widget type's type-specific settings, shown in the
// PropertiesPanel below the common Type/Name/Key fields (see
// PropertiesPanel, lib/core/propertiespanel.h). A type opts in by setting
// WidgetTypeInfo::configEditorFactory (lib/dashboard/widgetregistry.h) to a
// factory that builds one of these; types that don't register one simply
// show no config section. The panel owns the instance, calls setConfig()
// whenever the selection/config changes elsewhere (undo/redo, load), and
// listens for configChanged() to push edits back out — mirrors how
// DashboardWidget is the per-type extension point for the canvas cell
// itself, this is the analogous one for its properties editor.
class WidgetConfigEditor : public QWidget {
    Q_OBJECT

public:
    explicit WidgetConfigEditor(QWidget* parent = nullptr) : QWidget(parent) {}

    // One-way sync into the editor — must never emit configChanged().
    virtual void setConfig(const QJsonObject& config) = 0;

    virtual QJsonObject config() const = 0;

    // The device list, on creation and whenever it changes. Must not emit
    // configChanged().
    virtual void setAvailableDevices(const QVector<DeviceOption>& devices) {
        Q_UNUSED(devices);
    }

signals:
    // Emitted whenever the user edits something; the new value is fetched
    // via config() rather than passed here, same shape as the rest of the
    // panel's *ChangeRequested signals.
    void configChanged();
};

}  // namespace traceview
