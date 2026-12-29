#pragma once
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <string>
#include "controllerlib/ILogger.h"

/* newlib keeps two printf engines: referencing vsnprintf/snprintf links the float-capable
   one, which drags in dtoa, fiprintf and the wide-char conversions for ~41 KB of .text. A
   single snprintf anywhere in the image, vendored C included, is enough. No format string in
   the sysmodule uses a float conversion, so the device build takes the integer-only variants --
   and a %f added anywhere would print garbage rather than a number. */
#ifdef __SWITCH__
#define SYSCON_VSNPRINTF vsniprintf
#define SYSCON_SNPRINTF  sniprintf
#else
#define SYSCON_VSNPRINTF std::vsnprintf
#define SYSCON_SNPRINTF  std::snprintf
#endif

#if defined(__GNUC__)
#define SYSCON_PRINTF_FORMAT(format_index, first_arg) __attribute__((format(printf, format_index, first_arg)))
#else
#define SYSCON_PRINTF_FORMAT(format_index, first_arg)
#endif

namespace syscon
{
    class IFileManager;

    /*
        The log is process-wide: every thread writes to it. Lines are dropped until a LogFile is
        open, and again once it is destroyed.
    */
    class LogFile
    {
    public:
        LogFile(IFileManager &files, const std::string &path);
        ~LogFile();

        LogFile(const LogFile &) = delete;
        LogFile &operator=(const LogFile &) = delete;
    };

    void SetLogLevel(controllerlib::LogLevel level);
    bool IsLogEnabled(controllerlib::LogLevel level);

    void Log(controllerlib::LogLevel level, const char *format, std::va_list args) SYSCON_PRINTF_FORMAT(2, 0);
    void LogBuffer(controllerlib::LogLevel level, const uint8_t *buffer, size_t size);

    void LogTrace(const char *format, ...) SYSCON_PRINTF_FORMAT(1, 2);
    void LogDebug(const char *format, ...) SYSCON_PRINTF_FORMAT(1, 2);
    void LogPerf(const char *format, ...) SYSCON_PRINTF_FORMAT(1, 2);
    void LogInfo(const char *format, ...) SYSCON_PRINTF_FORMAT(1, 2);
    void LogWarning(const char *format, ...) SYSCON_PRINTF_FORMAT(1, 2);
    void LogError(const char *format, ...) SYSCON_PRINTF_FORMAT(1, 2);

    // Hands the process log to controllerlib.
    class Logger final : public controllerlib::ILogger
    {
    public:
        void Log(controllerlib::LogLevel level, const char *format, ...) override;
        void LogBuffer(controllerlib::LogLevel level, const uint8_t *buffer, size_t size) override;
        bool IsEnabled(controllerlib::LogLevel level) override;
    };
} // namespace syscon
