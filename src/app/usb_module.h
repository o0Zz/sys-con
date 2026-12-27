#pragma once

#include "config_handler.h"
#include "IFileManager.h"
namespace syscon::usb
{
    int Initialize(IFileManager &fileManager, const syscon::config::GlobalConfig &config);
    void Exit();

    // Sweeps the available interfaces again, rejected ones included: after controllers::Clear()
    // the released interfaces are available but no usb event says so.
    void Rescan();
} // namespace syscon::usb
