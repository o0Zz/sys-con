#pragma once

#include "Config.h"
#include "ControlService.h"
#include "ControllerRegistry.h"
#include "HdlsSession.h"
#include "HidMitmServer.h"
#include "IFileManager.h"
#include "NetworkPad.h"
#include "PowerManager.h"
#include "UdpSocketDriver.h"
#include "UsbDiscovery.h"

namespace syscon
{
    /*
        The sysmodule, from reading config.ini to shutdown. The entry point (__appInit, main) is
        in src/platform/system/Runtime.cpp. files must outlive the call.
    */
    void RunSysmodule(IFileManager &files);

    /*
        Every service sys-con runs. Run() starts them in the order below; they are destroyed in
        the reverse order, so each outlives the ones that use it: the virtual pads go before the
        MITM and hiddbg they are published through, and before the socket the network pad reads.
        The services know nothing of each other; App wires them together.
    */
    class App
    {
    public:
        App(IFileManager &files, const GlobalConfig &config);

        App(const App &) = delete;
        App &operator=(const App &) = delete;

        // Returns once the console shuts down or a client asks sys-con to exit.
        void Run();

    private:
        void ReloadConfig();
        void ReconnectControllers();

        const GlobalConfig m_config;
        ConfigFile m_config_file;
        HdlsSession m_hdls;
        HidMitmServer m_mitm;
        UdpSocketDriver m_sockets;
        ControllerRegistry m_controllers;
        NetworkPad m_network_pad;
        UsbDiscovery m_usb;
        PowerManager m_power;
        ControlService m_control;
    };
} // namespace syscon
