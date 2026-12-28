#pragma once

#include "controllerlib/ControllerConfig.h"
#include "PadStyle.h"
#include "IFileManager.h"
#include "controllerlib/ILogger.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace syscon
{
    inline constexpr const char *ConfigDirectory = "/config/sys-con/";
    inline constexpr const char *ConfigFilePath = "/config/sys-con/config.ini";
    inline constexpr const char *LogFilePath = "/config/sys-con/log.txt";

    // A USB vendor/product pair as config.ini writes it: "054c-0cda", or "054c-*" for a vendor.
    class VidPid
    {
    public:
        VidPid(uint16_t vendor_id, uint16_t product_id) : vid(vendor_id), pid(product_id) {}
        explicit VidPid(const std::string &text);

        std::string ToString() const;

        bool operator==(const VidPid &other) const = default;

        // "VID-*" parses to pid 0, which matches every product of that vendor.
        bool Matches(uint16_t vendor_id, uint16_t product_id) const
        {
            return vid == vendor_id && (pid == 0 || pid == product_id);
        }

        uint16_t vid;
        uint16_t pid;
    };

    // The values are config.ini's discovery_mode numbers.
    enum class DiscoveryMode
    {
        HidAndXbox = 0,
        VidPidAndXbox = 1,
        VidPid = 2,
    };

    // How USB controllers are published to the console as virtual pads.
    //  - Hiddbg: attach virtual devices through hiddbg/HDLS (HdlsGamepadHandler).
    //  - Mitm:   the same hiddbg devices, plus a hid MITM on the application and the Album
    //            for rumble and motion (MitmGamepadHandler + HidSharedMemoryManager).
    //  - Disabled: sys-con exits right after reading the config.
    enum class VirtualPadMode
    {
        Disabled,
        Hiddbg,
        Mitm,
    };

    struct GlobalConfig
    {
        uint16_t polling_timeout_ms{10};
        int8_t polling_thread_priority{41};
        controllerlib::LogLevel log_level{controllerlib::LogLevel::Info};
        DiscoveryMode discovery_mode{DiscoveryMode::HidAndXbox};
        std::vector<VidPid> discovery_vidpid;
        std::vector<VidPid> discovery_exclude_vidpid{VidPid(0x057e, 0x0000)};
        bool auto_add_controller{true};
        VirtualPadMode mode{VirtualPadMode::Hiddbg};

        // A profile section applied over every controller's own, e.g. [racing]; empty for none.
        std::string preset;

        // Network controller driven over UDP, for scripted input during testing. Off by default:
        // it opens a listening socket that anyone on the LAN can push button presses into, and
        // it costs a bsd:u session plus ~12 KiB of transfer memory when on. See
        // src/app/NetworkPad.h and tools/networkpad.py.
        bool network_controller{false};
        uint16_t network_controller_port{56789};
    };

    // One controller's sections of config.ini: what sys-con does with it, and what its driver gets.
    struct ControllerSettings
    {
        std::string driver;
        std::string profile;
        PadStyle style;
        controllerlib::ControllerConfig controller;
    };

    // Parses a vibration= value; the format is documented in config.ini.
    bool ParseRumbleTemplate(const char *value, controllerlib::ControllerRumbleConfig *rumble);

    // config.ini: read in full on every load, so an edit applies without a restart.
    class ConfigFile
    {
    public:
        ConfigFile(IFileManager &files, std::string path);

        // Empty when the file cannot be read.
        std::optional<GlobalConfig> LoadGlobal() const;

        /*
            [default], then the controller's profile, then its [VID-PID] section, then the
            [global] preset. With auto_add, a controller the file does not list is appended to
            it, under default_profile. Empty when the file cannot be read.
        */
        std::optional<ControllerSettings> LoadController(uint16_t vendor_id, uint16_t product_id, bool auto_add, const std::string &default_profile) const;

        // The driver= that [VID-PID] (or its profile) names, without adding the device to the file.
        std::string FindDriver(uint16_t vendor_id, uint16_t product_id) const;

    private:
        bool Read(std::string *contents) const;
        bool AppendController(const VidPid &id, const std::string &profile) const;
        bool LoadLayers(ControllerSettings *settings, uint16_t vendor_id, uint16_t product_id, bool auto_add, const std::string &default_profile) const;

        IFileManager &m_files;
        std::string m_path;
    };
} // namespace syscon
