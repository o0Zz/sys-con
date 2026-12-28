#include "App.h"

#include <switch.h>
#include <unistd.h>
#include <memory>
#include "HorizonResult.h"
#include "Log.h"
#include "version.h"

extern "C" char *fake_heap_start;

namespace syscon
{
    void RunSysmodule(IFileManager &files)
    {
        LogFile log(files, LogFilePath);

        const u32 version = hosversionGet();
        LogInfo("-----------------------------------------------------");
        LogInfo("SYS-CON started %s+%d-%s (Build date: %s %s) - https://github.com/o0Zz/sys-con", version::syscon_tag, version::syscon_commit_count, version::syscon_git_hash, __DATE__, __TIME__);
        LogInfo("OS version: %d.%d.%d", HOSVER_MAJOR(version), HOSVER_MINOR(version), HOSVER_MICRO(version));

        LogDebug("Initializing configuration ...");

        // Without a readable config.ini, sys-con runs on the built-in defaults.
        const GlobalConfig config = ConfigFile(files, ConfigFilePath).LoadGlobal().value_or(GlobalConfig{});

        SetLogLevel(config.log_level);

        if (config.mode == VirtualPadMode::Disabled)
        {
            LogInfo("sys-con is disabled (mode=disabled) - exiting");
            return;
        }

        // On the heap: the services' buffers would not fit on the main thread's stack.
        auto app = std::make_unique<App>(files, config);
        app->Run();
    }

    App::App(IFileManager &files, const GlobalConfig &config)
        : m_config(config),
          m_config_file(files, ConfigFilePath),
          m_controllers(config.mode),
          m_network_pad(m_config_file, m_sockets, m_controllers),
          m_usb(files, m_config_file, m_controllers),
          m_power([this] { m_controllers.Clear(); }, [this] { m_network_pad.Recreate(); }),
          m_control({.reload_config = [this] { ReloadConfig(); }, .reconnect_controllers = [this] { ReconnectControllers(); }},
                    config.mode != VirtualPadMode::Mitm)
    {
    }

    void App::Run()
    {
        LogDebug("Initializing controllers ...");

        LogDebug("Polling timeout: %d ms", m_config.polling_timeout_ms);
        m_controllers.SetPolling(m_config.polling_timeout_ms, m_config.polling_thread_priority);

        LogDebug("Initializing hiddbg HDLS ...");
        AbortOnFailure(m_hdls.Open(), StartupStep::HiddbgOpen);
        AbortOnFailure(m_hdls.AttachWorkBuffer(), StartupStep::HdlsWorkBuffer);

        if (m_config.mode == VirtualPadMode::Mitm)
        {
            LogDebug("Initializing HID MITM (mode=mitm) ...");
            AbortOnFailure(m_mitm.Start(), StartupStep::HidMitm);
        }

        LogDebug("Initializing USB stack ...");
        const Result usb_rc = m_usb.Start(m_config);
        if (R_FAILED(usb_rc))
            LogError("USB detection failed to start (Error: 0x%08X): no USB controller will be detected", usb_rc);

        if (m_config.network_controller)
            m_network_pad.Start(m_config.network_controller_port);

        LogDebug("Initializing power supply management ...");
        const Result power_rc = m_power.Start();
        if (R_FAILED(power_rc))
            LogError("Power management failed to start (Error: 0x%08X): controllers are not released on sleep or shutdown", power_rc);

        const Result control_rc = m_control.Start();
        if (R_FAILED(control_rc))
            LogError("The syscon service failed to start (Error: 0x%08X): Ultrahand cannot reload, reconnect or stop sys-con", control_rc);

        // newlib's mallinfo() reports nonsense on this toolchain; how far sbrk has moved into the
        // static heap is the high-water mark that actually decides INNER_HEAP_SIZE.
        LogInfo("Heap after startup: %ld bytes claimed", static_cast<long>(static_cast<char *>(sbrk(0)) - fake_heap_start));

        // A service that failed to start never signals: without power management nothing
        // reports a shutdown, and sys-con runs until the console stops it.
        s32 idx = 0;
        waitMulti(&idx, UINT64_MAX, m_power.ShutdownWaiter(), m_control.ExitWaiter());

        LogInfo("Shutting down sys-con ...");
    }

    void App::ReloadConfig()
    {
        const std::optional<GlobalConfig> config = m_config_file.LoadGlobal();
        if (!config)
            return;

        SetLogLevel(config->log_level);
        m_controllers.SetPolling(config->polling_timeout_ms, config->polling_thread_priority);
        LogInfo("Control: config reloaded (log_level=%d, polling_timeout_ms=%d, polling_thread_priority=%d, preset=%s); button mapping applies now, controller_type and colors on the next connection; mode, discovery_*, auto_add_controller and network_controller at the next start",
                static_cast<int>(config->log_level), config->polling_timeout_ms, config->polling_thread_priority,
                config->preset.empty() ? "none" : config->preset.c_str());
        m_controllers.ReloadMappings(m_config_file);
    }

    void App::ReconnectControllers()
    {
        LogInfo("Control: reconnecting every controller ...");
        m_controllers.Clear();
        m_network_pad.Recreate();
        m_usb.Rescan();
    }
} // namespace syscon
