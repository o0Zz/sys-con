#include "ControllerRegistry.h"
#include "Log.h"
#include "SwitchHDLHandler.h"
#include "SwitchKeyboardMouseHandler.h"
#include "SwitchMITMHandler.h"
#include "SwitchUSBInterface.h"
#include <algorithm>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        constexpr size_t MaxHandlers = 10;

        bool IsPlugged(SwitchDeviceHandler &handler, const std::vector<s32> &plugged_interface_ids)
        {
            for (auto &&interface : handler.GetDevice()->GetInterfaces())
            {
                const s32 id = static_cast<SwitchUSBInterface *>(interface.get())->GetID();
                if (std::find(plugged_interface_ids.begin(), plugged_interface_ids.end(), id) != plugged_interface_ids.end())
                    return true;
            }
            return false;
        }
    } // namespace

    ControllerRegistry::ControllerRegistry(VirtualPadMode mode)
        : m_mode(mode)
    {
        m_handlers.reserve(MaxHandlers);
    }

    ControllerRegistry::~ControllerRegistry()
    {
        Clear();
    }

    void ControllerRegistry::SetPolling(int32_t timeout_ms, int8_t thread_priority)
    {
        m_polling_timeout_ms = timeout_ms;
        m_polling_thread_priority = thread_priority;
    }

    bool ControllerRegistry::IsFull() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_handlers.size() >= MaxHandlers;
    }

    Result ControllerRegistry::Add(std::unique_ptr<SwitchDeviceHandler> &&handler)
    {
        const uint16_t vendor = handler->GetDevice()->GetVendor();
        const uint16_t product = handler->GetDevice()->GetProduct();

        Result rc = handler->Initialize();
        if (R_FAILED(rc))
        {
            LogError("Controller[%04x-%04x] Failed to initialize controller: Error: 0x%X (Module: 0x%X, Desc: 0x%X)", vendor, product, rc, R_MODULE(rc), R_DESCRIPTION(rc));
            return rc;
        }

        LogInfo("Controller[%04x-%04x] plugged !", vendor, product);

        std::lock_guard<std::mutex> lock(m_mutex);
        m_handlers.push_back(std::move(handler));
        return 0;
    }

    Result ControllerRegistry::AddGamepad(std::unique_ptr<IController> &&controller, bool removable)
    {
        std::unique_ptr<SwitchVirtualGamepadHandler> handler;
        if (m_mode == VirtualPadMode::Mitm)
            handler = std::make_unique<SwitchMITMHandler>(std::move(controller), m_polling_timeout_ms, m_polling_thread_priority);
        else
            handler = std::make_unique<SwitchHDLHandler>(std::move(controller), m_polling_timeout_ms, m_polling_thread_priority);

        handler->SetRemovable(removable);
        return Add(std::move(handler));
    }

    Result ControllerRegistry::AddKeyboard(std::unique_ptr<IUSBDevice> &&device)
    {
        return Add(std::make_unique<SwitchKeyboardHandler>(std::move(device), m_polling_timeout_ms, m_polling_thread_priority));
    }

    Result ControllerRegistry::AddMouse(std::unique_ptr<IUSBDevice> &&device)
    {
        return Add(std::make_unique<SwitchMouseHandler>(std::move(device), m_polling_timeout_ms, m_polling_thread_priority));
    }

    void ControllerRegistry::RemoveUnplugged(const std::vector<s32> &plugged_interface_ids)
    {
        /*
            A handler's destructor joins its polling thread and tears down USB, so it must not
            run while m_mutex is held: the USB thread holds the USB lock while it waits for
            m_mutex in Add. The unplugged handlers are moved out under the lock and destroyed
            once it is released.
        */
        std::vector<std::unique_ptr<SwitchDeviceHandler>> unplugged;
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            for (auto it = m_handlers.begin(); it != m_handlers.end();)
            {
                if (!(*it)->IsRemovable() || IsPlugged(**it, plugged_interface_ids))
                {
                    ++it;
                    continue;
                }

                LogInfo("Controller[%04x-%04x] unplugged !", (*it)->GetDevice()->GetVendor(), (*it)->GetDevice()->GetProduct());

                unplugged.push_back(std::move(*it));
                it = m_handlers.erase(it);
            }
        }
    }

    void ControllerRegistry::Clear()
    {
        LogDebug("Controllers clear (Release all controllers) !");

        // Destroyed outside m_mutex, as in RemoveUnplugged.
        std::vector<std::unique_ptr<SwitchDeviceHandler>> handlers;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            handlers.swap(m_handlers);
        }
    }

    void ControllerRegistry::ReloadMappings(const ConfigFile &config)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto &handler : m_handlers)
        {
            SwitchVirtualGamepadHandler *gamepad = handler->AsGamepad();
            if (gamepad == nullptr)
                continue;

            IUSBDevice *device = gamepad->GetDevice();
            std::optional<ControllerConfig> mapping = config.LoadController(device->GetVendor(), device->GetProduct(), false, "");
            if (!mapping)
            {
                LogError("Controller[%04x-%04x] mapping not reloaded: config.ini could not be read", device->GetVendor(), device->GetProduct());
                continue;
            }

            gamepad->QueueMapping(*mapping);
        }
    }
} // namespace syscon
