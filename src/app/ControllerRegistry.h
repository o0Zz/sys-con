#pragma once

#include "Config.h"
#include "controllerlib/IController.h"
#include "controllerlib/IUSBDevice.h"
#include <switch.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace syscon
{
    class DeviceHandler;
    class HdlsSession;

    /*
        The handler of every connected device. The USB threads add and remove them, the network
        pad adds its own, and the power and control threads clear them all.
    */
    class ControllerRegistry
    {
    public:
        // mode chooses the handler a gamepad gets: hiddbg/HDLS alone, or with the MITM.
        ControllerRegistry(VirtualPadMode mode, const HdlsSession &hdls);
        ~ControllerRegistry();

        ControllerRegistry(const ControllerRegistry &) = delete;
        ControllerRegistry &operator=(const ControllerRegistry &) = delete;

        // For the handlers created from now on.
        void SetThreadPriority(int8_t thread_priority);

        bool IsFull() const;

        // removable=false keeps RemoveUnplugged() away from the handler, for a controller that
        // did not come from USB and so has no usbHs interface to be found among the plugged ones.
        Result AddGamepad(std::unique_ptr<controllerlib::IController> &&controller, const PadStyle &style, bool removable = true);
        Result AddKeyboard(std::unique_ptr<controllerlib::IUSBDevice> &&device);
        Result AddMouse(std::unique_ptr<controllerlib::IUSBDevice> &&device);

        void RemoveUnplugged(const std::vector<s32> &plugged_interface_ids);
        void Clear();

        // Reads config.ini again for every connected gamepad and swaps its input mapping in place,
        // without detaching it. Type and colours stay as attached; keyboards and mice have no mapping.
        void ReloadMappings(const ConfigFile &config);

    private:
        Result Add(std::unique_ptr<DeviceHandler> &&handler);

        const VirtualPadMode m_mode;
        const HdlsSession &m_hdls;
        std::atomic<int8_t> m_thread_priority{0};

        mutable std::mutex m_mutex;
        std::vector<std::unique_ptr<DeviceHandler>> m_handlers;
    };
} // namespace syscon
