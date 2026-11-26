#pragma once

#include <QUndoCommand>

#include "devices/device.h"

namespace traceview {

class DevicesGrid;

// One QUndoCommand per DevicesGrid mutation, forwarding to its apply*()
// helpers (as in dashboard/dashboardcommands.h).

class AddDeviceCommand : public QUndoCommand {
public:
    // Display position; RemoveDeviceCommand::undo() restores it.
    AddDeviceCommand(DevicesGrid* grid, const Device& device, int index);

    void undo() override;
    void redo() override;

private:
    DevicesGrid* m_grid;
    Device m_device;
    int m_index;
};

class RemoveDeviceCommand : public QUndoCommand {
public:
    RemoveDeviceCommand(DevicesGrid* grid, const Device& device, int index);

    void undo() override;
    void redo() override;

private:
    DevicesGrid* m_grid;
    Device m_device;
    int m_index;
};

class UpdateDeviceCommand : public QUndoCommand {
public:
    UpdateDeviceCommand(DevicesGrid* grid, const Device& fromDevice, const Device& toDevice);

    void undo() override;
    void redo() override;

private:
    DevicesGrid* m_grid;
    Device m_fromDevice;
    Device m_toDevice;
};

}  // namespace traceview
