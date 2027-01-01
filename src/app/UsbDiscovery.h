#pragma once

#include "Config.h"
#include "ControllerRegistry.h"
#include "IFileManager.h"
#include "Thread.h"
#include <switch.h>
#include <mutex>
#include <string>
#include <vector>

namespace syscon
{
    /*
        Finds the USB devices sys-con takes, builds a controller (or keyboard, or mouse) for each
        and hands it to the registry; drops the ones that are unplugged.
    */
    class UsbDiscovery
    {
    public:
        UsbDiscovery(IFileManager &files, const ConfigFile &config, ControllerRegistry &controllers);
        ~UsbDiscovery();

        UsbDiscovery(const UsbDiscovery &) = delete;
        UsbDiscovery &operator=(const UsbDiscovery &) = delete;

        Result Start(const GlobalConfig &config);

        // Sweeps the available interfaces again, rejected ones included: after
        // ControllerRegistry::Clear() the released interfaces are available but no usb event
        // says so.
        void Rescan();

        enum class DeviceKind
        {
            Gamepad,
            Keyboard,
            Mouse,
        };

        struct Probe
        {
            UsbHsInterfaceFilter filter;
            DeviceKind kind;
            const char *default_profile;
            bool is_xbox; // Still probed with discovery_mode=1, which keeps Xbox controllers.
        };

    private:
        // usbHsCreateInterfaceAvailableEvent allows at most 3 events.
        static constexpr size_t MaxEvents = 3;
        static constexpr size_t MaxInterfaces = 8;

        void AddEvent(const UsbHsInterfaceFilter &filter, const std::string &name);
        void AddProbes(const GlobalConfig &config);

        void WatchArrivals();
        void WatchRemovals();

        s32 SelectDevice(const Probe &probe, UsbHsInterface *interfaces);
        void StartDevice(DeviceKind kind, const std::string &default_profile, UsbHsInterface *interfaces, s32 count);
        s32 SelectSwitch2Pro(UsbHsInterface *interfaces);
        void StartSwitch2Pro(UsbHsInterface *interfaces, s32 count);
        bool BelongsToDedicatedDriver(const UsbHsInterface &interface) const;
        bool IsRejected(const UsbHsInterface &interface) const;
        bool IsExcluded(const UsbHsInterface &interface) const;
        void Reject(const UsbHsInterface *interfaces, s32 count);
        void ForgetUnpluggedRejections();

        IFileManager &m_files;
        const ConfigFile &m_config;
        ControllerRegistry &m_controllers;

        bool m_auto_add = false;
        std::vector<VidPid> m_excluded;

        // Used by the arrival thread only.
        bool m_switch2pro_enabled = false;
        // One is plugged but not started yet: polled until it is, or rejected.
        bool m_switch2pro_waiting = false;
        int m_switch2pro_failures = 0;
        u64 m_switch2pro_retry_tick = 0; // Nonzero: a start failed, not tried again before this tick.

        // The built-in probes discovery_mode allows, then one per discovery_vidpid entry.
        std::vector<Probe> m_probes;

        /*
            Interfaces whose controller failed to start. A failed start releases the interface, so
            without this it is available again on the next sweep and retried every millisecond.
            They are forgotten once they are no longer present.
        */
        std::vector<s32> m_rejected_interface_ids;

        Event m_events[MaxEvents] = {};
        size_t m_event_count = 0;
        UEvent m_rescan_event;
        // The usb events, then m_rescan_event, then the arrival thread's stop event.
        Waiter m_waiters[MaxEvents + 2] = {};

        // Kept off the threads' stacks. Both belong to the arrival thread.
        UsbHsInterface m_selected[MaxInterfaces] = {};
        UsbHsInterface m_found[MaxInterfaces] = {};

        /*
            Every controller's interfaces at once, for the removal thread: a controller none of
            whose interfaces is listed counts as unplugged. Room for the registry's 10 controllers
            with 3 interfaces each.
        */
        static constexpr size_t MaxAcquiredInterfaces = 30;
        UsbHsInterface m_acquired[MaxAcquiredInterfaces] = {};

        /*
            Held while a controller starts and while the unplugged ones are removed: a list of
            acquired interfaces taken during a start would not name the controller it adds, which
            would then be torn down as unplugged, or kept although it was unplugged meanwhile.
        */
        std::mutex m_plug_mutex;

        Thread m_arrival_thread;
        Thread m_removal_thread;
    };
} // namespace syscon
