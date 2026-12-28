#include "NetworkPad.h"
#include "UdpDevice.h"
#include "Log.h"
#include "controllerlib/drivers/NetworkController.h"
#include <switch.h>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        /*
            bsd:u may not be up yet: sys-con is a boot2 sysmodule and starts early. Retry for a
            few seconds, then give up quietly - this is an opt-in testing feature and must never
            be a reason for the console not to finish booting.
        */
        constexpr int SocketStartAttempts = 10;
        constexpr s64 SocketStartRetryDelayNs = 500'000'000;
    } // namespace

    NetworkPad::NetworkPad(const ConfigFile &config, UdpSocketDriver &sockets, ControllerRegistry &controllers)
        : m_config(config),
          m_sockets(sockets),
          m_controllers(controllers)
    {
    }

    void NetworkPad::Start(uint16_t port)
    {
        m_port = port;

        LogInfo("Initializing network controller (UDP port %d) ...", m_port);

        Result rc = 0;
        for (int attempt = 0; attempt < SocketStartAttempts; attempt++)
        {
            rc = m_sockets.Start();
            if (R_SUCCEEDED(rc))
                break;

            svcSleepThread(SocketStartRetryDelayNs);
        }

        if (R_FAILED(rc))
        {
            LogError("NetworkPad: socket driver unavailable after %d attempts (0x%08X) - network controller disabled", SocketStartAttempts, rc);
            return;
        }

        m_started = AddPad();
    }

    void NetworkPad::Recreate()
    {
        if (!m_started)
            return;

        LogDebug("NetworkPad: re-creating the network controller ...");

        // The handler, and with it the bound socket, went away with ControllerRegistry::Clear().
        // The socket driver is still up, so only the pad has to come back.
        if (!AddPad())
            LogError("NetworkPad: could not re-create the network controller");
    }

    bool NetworkPad::AddPad()
    {
        // auto_add is false on purpose: this release ships a [ffff-0001] section, and appending
        // another one to the user's file would be noise, not help.
        std::optional<ControllerSettings> settings = m_config.LoadController(UdpDevice::VendorId, UdpDevice::ProductId, false, "network");
        if (!settings || settings->driver != "network")
        {
            LogError("NetworkPad: config.ini has no [network] profile - network controller disabled");
            return false;
        }

        auto device = std::make_unique<UdpDevice>(m_port);
        auto controller = std::make_unique<NetworkController>(std::move(device), settings->controller, std::make_unique<Logger>());

        // removable=false: RemoveUnplugged() looks for usbHs interface IDs, and this pad has
        // none - it would otherwise be destroyed the next time a real device is plugged or
        // unplugged. See DeviceHandler::SetRemovable.
        const Result rc = m_controllers.AddGamepad(std::move(controller), settings->style, false);
        if (R_FAILED(rc))
        {
            LogError("NetworkPad: failed to create the network controller (0x%08X)", rc);
            return false;
        }

        return true;
    }
} // namespace syscon
