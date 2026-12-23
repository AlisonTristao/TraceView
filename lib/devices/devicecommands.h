#pragma once

#include <QUndoCommand>

#include "devices/device.h"

namespace traceview {

class DevicesGrid;

// One QUndoCommand per DevicesGrid mutation, forwarding to its apply*()
// helpers (as in dashboard/dashboardcommands.h).

class DeviceCommand : public QUndoCommand {
public:
    using QUndoCommand::QUndoCommand;

    // The device before and after redo() (the other way round for undo());
    // an empty id where the project does not have it.
    virtual Device before() const = 0;
    virtual Device after() const = 0;
};

class AddDeviceCommand : public DeviceCommand {
public:
    // Display position; RemoveDeviceCommand::undo() restores it.
    AddDeviceCommand(DevicesGrid* grid, const Device& device, int index);

    void undo() override;
    void redo() override;
    Device before() const override {
        return Device();
    }
    Device after() const override {
        return m_device;
    }

private:
    DevicesGrid* m_grid;
    Device m_device;
    int m_index;
};

class RemoveDeviceCommand : public DeviceCommand {
public:
    RemoveDeviceCommand(DevicesGrid* grid, const Device& device, int index);

    void undo() override;
    void redo() override;
    Device before() const override {
        return m_device;
    }
    Device after() const override {
        return Device();
    }

private:
    DevicesGrid* m_grid;
    Device m_device;
    int m_index;
};

class UpdateDeviceCommand : public DeviceCommand {
public:
    UpdateDeviceCommand(DevicesGrid* grid, const Device& fromDevice, const Device& toDevice);

    void undo() override;
    void redo() override;
    Device before() const override {
        return m_fromDevice;
    }
    Device after() const override {
        return m_toDevice;
    }

private:
    DevicesGrid* m_grid;
    Device m_fromDevice;
    Device m_toDevice;
};

}  // namespace traceview
