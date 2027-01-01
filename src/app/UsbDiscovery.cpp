#include "UsbDiscovery.h"
#include "controllerlib/Controllers.h"
#include "controllerlib/HidKeyboardMouse.h"
#include "HorizonResult.h"
#include "Log.h"
#include "UsbDevice.h"
#include "UsbHsLock.h"
#include <algorithm>
#include <cstring>
#include <mutex>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        using DeviceKind = UsbDiscovery::DeviceKind;
        using Probe = UsbDiscovery::Probe;

        constexpr u64 OneMillisecondNs = 1'000'000;
        constexpr u64 OneSecondNs = 1'000'000'000;

        const VidPid Switch2Pro(Switch2ProController::VendorId, Switch2ProController::ProductId);
        // The console takes its HID interface when it gets there first, and may let it go again.
        constexpr u64 Switch2ProRetryNs = 3 * OneSecondNs;
        constexpr int MaxSwitch2ProFailures = 3;

        bool IsSwitch2Pro(const UsbHsInterface &interface)
        {
            return Switch2Pro.Matches(interface.device_desc.idVendor, interface.device_desc.idProduct);
        }

        constexpr u16 InterfaceClassSubClassProtocol = UsbHsInterfaceFilterFlags_bInterfaceClass | UsbHsInterfaceFilterFlags_bInterfaceSubClass | UsbHsInterfaceFilterFlags_bInterfaceProtocol;
        constexpr u16 InterfaceVidPid = UsbHsInterfaceFilterFlags_idVendor | UsbHsInterfaceFilterFlags_idProduct;

        // Probed in order; the first match decides the profile the config falls back to.
        // Keyboards and mice come before the HID catch-all so it never turns one into a pad.
        constexpr Probe BuiltInProbes[] = {
            {{.Flags = InterfaceVidPid, .idVendor = 0x045e, .idProduct = 0x02e6}, DeviceKind::Gamepad, "xboxadapter", true},
            {{.Flags = InterfaceVidPid, .idVendor = 0x045e, .idProduct = 0x02fe}, DeviceKind::Gamepad, "xboxadapter", true},
            {{.Flags = InterfaceClassSubClassProtocol, .bInterfaceClass = USB_CLASS_VENDOR_SPEC, .bInterfaceSubClass = 0x5D, .bInterfaceProtocol = 0x01}, DeviceKind::Gamepad, "xbox360", true},
            {{.Flags = InterfaceClassSubClassProtocol, .bInterfaceClass = USB_CLASS_VENDOR_SPEC, .bInterfaceSubClass = 0x5D, .bInterfaceProtocol = 0x81}, DeviceKind::Gamepad, "xbox360w", true},
            {{.Flags = InterfaceClassSubClassProtocol, .bInterfaceClass = USB_CLASS_VENDOR_SPEC, .bInterfaceSubClass = 0x47, .bInterfaceProtocol = 0xD0}, DeviceKind::Gamepad, "xboxone", true},
            {{.Flags = InterfaceClassSubClassProtocol, .bInterfaceClass = 0x58, .bInterfaceSubClass = 0x42, .bInterfaceProtocol = 0x00}, DeviceKind::Gamepad, "xbox", true},
            {{.Flags = InterfaceClassSubClassProtocol, .bInterfaceClass = USB_CLASS_HID, .bInterfaceSubClass = HidSubclassBoot, .bInterfaceProtocol = HidProtocolKeyboard}, DeviceKind::Keyboard, "", false},
            {{.Flags = InterfaceClassSubClassProtocol, .bInterfaceClass = USB_CLASS_HID, .bInterfaceSubClass = HidSubclassBoot, .bInterfaceProtocol = HidProtocolMouse}, DeviceKind::Mouse, "", false},
            {{.Flags = UsbHsInterfaceFilterFlags_bInterfaceClass, .bInterfaceClass = USB_CLASS_HID}, DeviceKind::Gamepad, "", false},
        };

        // Microsoft's own name, so the file goes on the SD card exactly as extracted from the .cab.
        const std::string XboxAdapterFirmwarePath = std::string(ConfigDirectory) + "FW_ACC_00U.bin";

        // A missing file reads as an empty image; the driver reports it.
        class FileFirmwareSource final : public IFirmwareSource
        {
        public:
            FileFirmwareSource(IFileManager &files, const std::string &path) : m_path(path), m_file(files.Open(path, OpenMode::Read)) {}

            size_t Read(uint8_t *buffer, size_t size) override { return m_file ? m_file->Read(buffer, size) : 0; }
            const char *GetName() const override { return m_path.c_str(); }

        private:
            std::string m_path;
            std::unique_ptr<IFile> m_file;
        };

        template <typename T>
        std::unique_ptr<IController> MakeController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, IFileManager &)
        {
            return std::make_unique<T>(std::move(device), config, std::make_unique<Logger>());
        }

        std::unique_ptr<IController> MakeXboxWirelessAdapter(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, IFileManager &files)
        {
            return std::make_unique<XboxWirelessAdapter>(std::move(device), config, std::make_unique<Logger>(), std::make_unique<FileFirmwareSource>(files, XboxAdapterFirmwarePath));
        }

        constexpr struct
        {
            const char *driver;
            const char *name;
            std::unique_ptr<IController> (*Make)(std::unique_ptr<IUSBDevice> &&, const ControllerConfig &, IFileManager &);
        } Drivers[] = {
            {"dualshock3", "Dualshock 3", MakeController<Dualshock3Controller>},
            {"xbox360w", "Xbox 360 Wireless", MakeController<Xbox360WirelessController>},
            {"xbox360", "Xbox 360", MakeController<Xbox360Controller>},
            // One Xbox One controller exposes 2 interfaces, and the driver takes both.
            {"xboxone", "Xbox One", MakeController<XboxOneController>},
            {"xboxadapter", "Xbox Wireless Adapter", MakeXboxWirelessAdapter},
            {"xbox", "Xbox 1st gen", MakeController<XboxController>},
            {"switch", "Switch", MakeController<SwitchController>},
            {"wii", "Wii", MakeController<WiiController>},
            {"sinput", "SInput", MakeController<SInputController>},
            {"steam2026", "Steam Controller 2026", MakeController<SteamController2026>},
        };

        s32 QueryAcquiredInterfaces(UsbHsInterface *interfaces, size_t size)
        {
            UsbHsLock usb_lock;
            s32 count = 0;
            if (R_SUCCEEDED(usbHsQueryAcquiredInterfaces(interfaces, size, &count)))
                return count;
            return 0;
        }

        s32 QueryAvailableInterfaces(UsbHsInterface *interfaces, size_t size, const UsbHsInterfaceFilter &filter)
        {
            UsbHsLock usb_lock;
            s32 count = 0;
            std::memset(interfaces, 0, size);
            if (R_SUCCEEDED(usbHsQueryAvailableInterfaces(&filter, interfaces, size, &count)))
                return count;
            return 0;
        }

        UsbHsInterfaceFilter DeviceFilter(const VidPid &vidpid)
        {
            UsbHsInterfaceFilter filter{.Flags = UsbHsInterfaceFilterFlags_idVendor, .idVendor = vidpid.vid};
            if (vidpid.pid != 0)
            {
                filter.Flags |= UsbHsInterfaceFilterFlags_idProduct;
                filter.idProduct = vidpid.pid;
            }
            return filter;
        }
    } // namespace

    UsbDiscovery::UsbDiscovery(IFileManager &files, const ConfigFile &config, ControllerRegistry &controllers)
        : m_files(files),
          m_config(config),
          m_controllers(controllers),
          m_arrival_thread(0x4000, 0x3A, -2),
          m_removal_thread(0x4000, 0x2C, -2)
    {
        ueventCreate(&m_rescan_event, true);
    }

    UsbDiscovery::~UsbDiscovery()
    {
        m_arrival_thread.Stop();
        m_removal_thread.Stop();

        for (size_t i = 0; i < m_event_count; i++)
        {
            UsbHsLock usb_lock;
            usbHsDestroyInterfaceAvailableEvent(&m_events[i], i);
        }
    }

    Result UsbDiscovery::Start(const GlobalConfig &config)
    {
        const DiscoveryMode mode = config.discovery_mode;

        m_auto_add = config.auto_add_controller;
        m_excluded = config.discovery_exclude_vidpid;

        LogInfo("USB configuration: Discovery mode(%d), Auto add controller(%s)", static_cast<int>(mode), m_auto_add ? "true" : "false");
        for (const VidPid &vidpid : m_excluded)
            LogInfo("USB exclusion: %s is never taken", vidpid.ToString().c_str());

        // Only its own vid-pid excludes it: 057e-* means the controllers the console drives itself.
        const bool excluded = std::find(m_excluded.begin(), m_excluded.end(), Switch2Pro) != m_excluded.end();
        const bool listed = std::any_of(config.discovery_vidpid.begin(), config.discovery_vidpid.end(), [](const VidPid &vidpid)
                                        { return vidpid.Matches(Switch2Pro.vid, Switch2Pro.pid); });
        m_switch2pro_enabled = !excluded && (mode == DiscoveryMode::HidAndXbox || listed);
        LogInfo("Switch 2 Pro Controller: %s", m_switch2pro_enabled ? "taken" : "left alone, as configured");

        if (mode == DiscoveryMode::HidAndXbox || mode == DiscoveryMode::VidPidAndXbox)
            AddEvent({.Flags = UsbHsInterfaceFilterFlags_bcdDevice_Min, .bcdDevice_Min = 0x0000}, "XBOX");

        // Causes issues with native Switch controllers.
        if (mode == DiscoveryMode::HidAndXbox)
            AddEvent({.Flags = UsbHsInterfaceFilterFlags_bInterfaceClass | UsbHsInterfaceFilterFlags_bcdDevice_Min, .bcdDevice_Min = 0x0000, .bInterfaceClass = USB_CLASS_HID}, "USB_CLASS_HID");

        if (mode == DiscoveryMode::VidPid || mode == DiscoveryMode::VidPidAndXbox)
        {
            for (const VidPid &vidpid : config.discovery_vidpid)
                AddEvent(DeviceFilter(vidpid), vidpid.ToString());
        }

        if (m_event_count == 0)
            LogError("No USB event could be created (discovery_mode=%d, %d discovery_vidpid entries): only devices plugged at boot will be detected", static_cast<int>(mode), static_cast<int>(config.discovery_vidpid.size()));

        AddProbes(config);

        m_waiters[m_event_count] = waiterForUEvent(&m_rescan_event);
        m_waiters[m_event_count + 1] = m_arrival_thread.StopWaiter();

        const Result rc = m_arrival_thread.Start([this] { WatchArrivals(); });
        if (R_FAILED(rc))
            return rc;
        return m_removal_thread.Start([this] { WatchRemovals(); });
    }

    void UsbDiscovery::Rescan()
    {
        ueventSignal(&m_rescan_event);
    }

    void UsbDiscovery::AddEvent(const UsbHsInterfaceFilter &filter, const std::string &name)
    {
        UsbHsLock usb_lock;

        if (m_event_count >= MaxEvents)
        {
            LogError("Unable to add the USB event for filter %s (Max USB events reached !)", name.c_str());
            return;
        }

        LogDebug("Adding event with filter: %s (%zu/%zu)...", name.c_str(), m_event_count + 1, MaxEvents);
        const Result rc = usbHsCreateInterfaceAvailableEvent(&m_events[m_event_count], true, m_event_count, &filter);
        if (R_FAILED(rc))
        {
            LogError("Unable to create the USB event for filter %s (Error: 0x%08X)", name.c_str(), rc);
            return;
        }

        m_waiters[m_event_count] = waiterForEvent(&m_events[m_event_count]);
        m_event_count++;
    }

    // The events only decide when to look; the probes decide what is taken.
    void UsbDiscovery::AddProbes(const GlobalConfig &config)
    {
        const DiscoveryMode mode = config.discovery_mode;

        for (const Probe &probe : BuiltInProbes)
        {
            if (mode == DiscoveryMode::HidAndXbox || (mode == DiscoveryMode::VidPidAndXbox && probe.is_xbox))
                m_probes.push_back(probe);
        }

        if (mode == DiscoveryMode::HidAndXbox)
            return;

        // A listed device is still told apart by its interfaces: a keyboard or mouse it exposes
        // is not taken for a pad.
        for (const VidPid &vidpid : config.discovery_vidpid)
        {
            const UsbHsInterfaceFilter device = DeviceFilter(vidpid);

            UsbHsInterfaceFilter keyboard = device;
            keyboard.Flags |= InterfaceClassSubClassProtocol;
            keyboard.bInterfaceClass = USB_CLASS_HID;
            keyboard.bInterfaceSubClass = HidSubclassBoot;
            keyboard.bInterfaceProtocol = HidProtocolKeyboard;

            UsbHsInterfaceFilter mouse = keyboard;
            mouse.bInterfaceProtocol = HidProtocolMouse;

            m_probes.push_back({keyboard, DeviceKind::Keyboard, "", false});
            m_probes.push_back({mouse, DeviceKind::Mouse, "", false});
            m_probes.push_back({device, DeviceKind::Gamepad, "", false});
        }
    }

    void UsbDiscovery::WatchArrivals()
    {
        /*
            usbHs's wait never returns in some cases (Xbox Series controllers, #14): the first
            waits use a 1 ms timeout so a device already present is found, and only once nothing
            is left does the thread wait for an event.
        */
        u64 timeout_ns = OneMillisecondNs;
        bool limit_logged = false;

        while (!m_arrival_thread.IsStopRequested())
        {
            s32 idx = 0;
            const Result rc = waitObjects(&idx, m_waiters, m_event_count + 2, timeout_ns);
            if (R_SUCCEEDED(rc) && static_cast<size_t>(idx) == m_event_count + 1)
                return;
            if (R_FAILED(rc) && R_VALUE(rc) != KERNELRESULT(TimedOut))
            {
                LogError("Waiting for USB devices failed (Error: 0x%08X)", rc);
                svcSleepThread(OneSecondNs);
                continue;
            }

            LogDebug("New USB device detected (Or polling timeout), checking for controllers ...");

            /*
                The USB lock is not held across a start: a start takes 100-250 ms, no other
                controller's input thread could re-post its read for that long, and a pad that
                talks with no read posted wedges its interrupt IN endpoint for 30-60 s. A start
                still never overlaps a probe, both run on this thread.
            */
            std::lock_guard<std::mutex> plug_lock(m_plug_mutex);

            if (R_SUCCEEDED(rc) && static_cast<size_t>(idx) == m_event_count)
                m_rejected_interface_ids.clear();
            ForgetUnpluggedRejections();

            s32 count = SelectSwitch2Pro(m_selected);
            const Probe *matched = nullptr;
            for (size_t i = 0; count == 0 && i < m_probes.size(); i++)
            {
                if ((count = SelectDevice(m_probes[i], m_selected)) > 0)
                    matched = &m_probes[i];
            }

            if (count == 0)
            {
                LogDebug("No HID or XBOX interfaces found !");
                // Its interfaces arrive one at a time, and a lost race with the console is tried again.
                timeout_ns = m_switch2pro_waiting ? OneSecondNs : UINT64_MAX;
                continue;
            }

            /*
                The device stays available, so it is seen again on every sweep: one log, and a
                slow retry that picks it up once another controller is unplugged.
            */
            if (m_controllers.IsFull())
            {
                if (!limit_logged)
                    LogError("Reach controller limit - Can't add anymore controller !");
                limit_logged = true;
                timeout_ns = OneSecondNs;
                continue;
            }

            limit_logged = false;
            // Another controller may be waiting right behind this one.
            timeout_ns = OneMillisecondNs;

            if (matched == nullptr)
                StartSwitch2Pro(m_selected, count);
            else
                StartDevice(matched->kind, matched->default_profile, m_selected, count);
        }
    }

    void UsbDiscovery::WatchRemovals()
    {
        const Waiter waiters[] = {waiterForEvent(usbHsGetInterfaceStateChangeEvent()), m_removal_thread.StopWaiter()};

        while (true)
        {
            s32 idx = 0;
            const Result rc = waitObjects(&idx, waiters, 2, UINT64_MAX);
            if (R_SUCCEEDED(rc) && idx == 1)
                return;
            if (R_FAILED(rc))
                continue;

            eventClear(usbHsGetInterfaceStateChangeEvent());

            LogDebug("USBInterface state was changed !");

            std::lock_guard<std::mutex> plug_lock(m_plug_mutex);
            const s32 count = QueryAcquiredInterfaces(m_acquired, sizeof(m_acquired));

            LogDebug("USBInterface %d interfaces acquired !", count);

            // usb:hs documents no maximum: past the buffer, the interfaces it could not list would
            // read as unplugged and their controllers be removed.
            if (static_cast<size_t>(count) > MaxAcquiredInterfaces)
            {
                LogError("%d interfaces acquired, more than the %d the unplug check can list: nothing removed", count, static_cast<int>(MaxAcquiredInterfaces));
                continue;
            }

            std::vector<s32> plugged_interface_ids;
            for (s32 i = 0; i < count; i++)
                plugged_interface_ids.push_back(m_acquired[i].inf.ID);

            m_controllers.RemoveUnplugged(plugged_interface_ids);
        }
    }

    // A pad with a dedicated driver may expose boot keyboard/mouse interfaces of its own
    // (Steam controllers do); those stay with the pad.
    bool UsbDiscovery::BelongsToDedicatedDriver(const UsbHsInterface &interface) const
    {
        return !m_config.FindDriver(interface.device_desc.idVendor, interface.device_desc.idProduct).empty();
    }

    bool UsbDiscovery::IsRejected(const UsbHsInterface &interface) const
    {
        return std::find(m_rejected_interface_ids.begin(), m_rejected_interface_ids.end(), interface.inf.ID) != m_rejected_interface_ids.end();
    }

    bool UsbDiscovery::IsExcluded(const UsbHsInterface &interface) const
    {
        return std::any_of(m_excluded.begin(), m_excluded.end(), [&interface](const VidPid &vidpid)
                           { return vidpid.Matches(interface.device_desc.idVendor, interface.device_desc.idProduct); });
    }

    void UsbDiscovery::Reject(const UsbHsInterface *interfaces, s32 count)
    {
        LogError("USB device [%04x-%04x] failed to start - ignoring it until it is replugged", interfaces[0].device_desc.idVendor, interfaces[0].device_desc.idProduct);
        for (s32 i = 0; i < count; i++)
            m_rejected_interface_ids.push_back(interfaces[i].inf.ID);
    }

    void UsbDiscovery::ForgetUnpluggedRejections()
    {
        if (m_rejected_interface_ids.empty())
            return;

        const UsbHsInterfaceFilter any{.Flags = UsbHsInterfaceFilterFlags_bcdDevice_Min, .bcdDevice_Min = 0x0000};
        const s32 count = QueryAvailableInterfaces(m_found, sizeof(m_found), any);

        size_t kept = 0;
        for (const s32 id : m_rejected_interface_ids)
        {
            for (s32 i = 0; i < count; i++)
            {
                if (m_found[i].inf.ID == id)
                {
                    m_rejected_interface_ids[kept++] = id;
                    break;
                }
            }
        }
        m_rejected_interface_ids.resize(kept);
    }

    /*
        usbHsQueryAvailableInterfaces matches interfaces, not devices: two identical pads give
        one list. Only the interfaces of the first usable device are kept, so each device
        becomes its own controller.
    */
    s32 UsbDiscovery::SelectDevice(const Probe &probe, UsbHsInterface *interfaces)
    {
        const s32 total = QueryAvailableInterfaces(m_found, sizeof(m_found), probe.filter);

        s32 count = 0;
        for (s32 i = 0; i < total; i++)
        {
            if (IsRejected(m_found[i]) || IsExcluded(m_found[i]) || IsSwitch2Pro(m_found[i]))
                continue;

            if (count == 0)
            {
                if (probe.kind != DeviceKind::Gamepad && BelongsToDedicatedDriver(m_found[i]))
                    continue;
            }
            else if (m_found[i].busID != interfaces[0].busID || m_found[i].deviceID != interfaces[0].deviceID)
                continue;

            interfaces[count++] = m_found[i];
        }

        return count;
    }

    /*
        The HID and the vendor interface of one Switch 2 Pro Controller, in that order, because the
        console only competes for the first; nothing until both are there. The audio interfaces are
        left to the console.
    */
    s32 UsbDiscovery::SelectSwitch2Pro(UsbHsInterface *interfaces)
    {
        m_switch2pro_waiting = false;
        if (!m_switch2pro_enabled)
            return 0;

        if (m_switch2pro_retry_tick != 0)
        {
            m_switch2pro_waiting = true;
            if (armGetSystemTick() < m_switch2pro_retry_tick)
                return 0;
            m_switch2pro_retry_tick = 0;
        }

        const s32 total = QueryAvailableInterfaces(m_found, sizeof(m_found), DeviceFilter(Switch2Pro));
        for (s32 i = 0; i < total; i++)
        {
            if (m_found[i].inf.interface_desc.bInterfaceClass != USB_CLASS_VENDOR_SPEC || IsRejected(m_found[i]))
                continue;

            m_switch2pro_waiting = true;
            for (s32 j = 0; j < total; j++)
            {
                if (m_found[j].inf.interface_desc.bInterfaceClass != USB_CLASS_HID || m_found[j].busID != m_found[i].busID || m_found[j].deviceID != m_found[i].deviceID)
                    continue;

                interfaces[0] = m_found[j];
                interfaces[1] = m_found[i];
                return 2;
            }
        }
        return 0;
    }

    /*
        The interfaces are acquired before anything slow: reading config.ini or writing a log line
        is long enough for the console to take the HID interface.
    */
    void UsbDiscovery::StartSwitch2Pro(UsbHsInterface *interfaces, s32 count)
    {
        auto device = std::make_unique<UsbDevice>(interfaces, count);
        const Status acquired = device->Acquire();

        LogInfo("Switch 2 Pro Controller found (bus %u, device %u): %s", interfaces[0].busID, interfaces[0].deviceID, acquired == Status::Success ? "acquired" : "the console was faster");

        Result rc = ToHorizonResult(acquired);
        if (acquired == Status::Success)
        {
            const ControllerSettings settings = m_config.LoadController(Switch2Pro.vid, Switch2Pro.pid, m_auto_add, "switch2pro").value_or(ControllerSettings{});
            rc = m_controllers.AddGamepad(std::make_unique<Switch2ProController>(std::move(device), settings.controller, std::make_unique<Logger>()), settings.style);
        }
        else
            device->Close();

        if (R_SUCCEEDED(rc))
        {
            m_switch2pro_failures = 0;
            return;
        }

        if (++m_switch2pro_failures >= MaxSwitch2ProFailures)
        {
            m_switch2pro_failures = 0;
            Reject(interfaces, count);
            return;
        }
        m_switch2pro_retry_tick = armGetSystemTick() + armNsToTicks(Switch2ProRetryNs);
    }

    // A start that fails rejects the interfaces it was given until they are replugged.
    void UsbDiscovery::StartDevice(DeviceKind kind, const std::string &default_profile, UsbHsInterface *interfaces, s32 count)
    {
        const UsbHsInterface *interface = &interfaces[0];

        LogInfo("Trying to initialize USB device: [%04x-%04x] (Class: 0x%02X, SubClass: 0x%02X, Protocol: 0x%02X, bcd: 0x%04X)...",
                interface->device_desc.idVendor,
                interface->device_desc.idProduct,
                interface->device_desc.bDeviceClass,
                interface->device_desc.bDeviceSubClass,
                interface->device_desc.bDeviceProtocol,
                interface->device_desc.bcdDevice);

        if (kind == DeviceKind::Keyboard)
        {
            LogInfo("Initializing keyboard ...");
            if (R_FAILED(m_controllers.AddKeyboard(std::make_unique<UsbDevice>(interfaces, 1))))
                Reject(interfaces, 1);
            return;
        }

        if (kind == DeviceKind::Mouse)
        {
            LogInfo("Initializing mouse ...");
            if (R_FAILED(m_controllers.AddMouse(std::make_unique<UsbDevice>(interfaces, 1))))
                Reject(interfaces, 1);
            return;
        }

        // A config.ini that cannot be read leaves the controller on the built-in defaults.
        const ControllerSettings settings = m_config.LoadController(interface->device_desc.idVendor, interface->device_desc.idProduct, m_auto_add, default_profile).value_or(ControllerSettings{});

        const auto *driver = std::find_if(std::begin(Drivers), std::end(Drivers), [&settings](const auto &candidate)
                                          { return settings.driver == candidate.driver; });

        if (driver != std::end(Drivers))
        {
            LogInfo("Initializing %s controller (Interface count: %d) ...", driver->name, count);
            if (R_FAILED(m_controllers.AddGamepad(driver->Make(std::make_unique<UsbDevice>(interfaces, count), settings.controller, m_files), settings.style)))
                Reject(interfaces, count);
            return;
        }

        // A generic HID device is driven through its first interface only; the others are
        // probed on their own.
        LogInfo("Initializing Generic controller ...");
        if (R_FAILED(m_controllers.AddGamepad(std::make_unique<GenericHIDController>(std::make_unique<UsbDevice>(interfaces, 1), settings.controller, std::make_unique<Logger>()), settings.style)))
            Reject(interfaces, 1);
    }
} // namespace syscon
