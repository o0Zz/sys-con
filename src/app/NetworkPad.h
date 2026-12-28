#pragma once

#include "Config.h"
#include "ControllerRegistry.h"
#include "UdpSocketDriver.h"
#include <cstdint>

namespace syscon
{
    /*
        The network controller driven over UDP (config.ini: network_controller=1).

        The testing counterpart of UsbDiscovery: instead of discovering a controller on the USB
        bus, it creates one whose reports arrive as datagrams, and hands it to the registry like
        any other. Everything downstream - mapping, deadzones, combos, and both virtual-pad
        handlers - is the ordinary path, which is the point: a test driving this pad exercises
        the same code a real controller does.

        See tools/networkpad.py for the sender, and src/platform/network/UdpDevice.h for the transport.
    */
    class NetworkPad
    {
    public:
        // sockets must outlive controllers: the pad's socket closes with its handler.
        NetworkPad(const ConfigFile &config, UdpSocketDriver &sockets, ControllerRegistry &controllers);

        /*
            Never fatal: a failure (no network, bsd:u not up, port already taken) logs and leaves
            the console without the network pad, rather than taking the sysmodule down with it.
        */
        void Start(uint16_t port);

        /*
            Creates the pad again after ControllerRegistry::Clear(), which destroys every handler
            including this one: on wake and on a reconnect. Nothing else brings it back, since it
            is not a USB device. Does nothing when the pad was never started.
        */
        void Recreate();

    private:
        bool AddPad();

        const ConfigFile &m_config;
        UdpSocketDriver &m_sockets;
        ControllerRegistry &m_controllers;
        uint16_t m_port = 0;
        bool m_started = false;
    };
} // namespace syscon
