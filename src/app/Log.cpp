#include "Log.h"
#include "IFileManager.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <inttypes.h>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        // A log at least this large at startup is started over.
        constexpr size_t LogFileStartSizeMax = 128 * 1024;

        // Checked on every write, against a count kept in memory: a busy session (log_level=0, a
        // device that keeps failing) must not fill the SD card before the next boot trims the file.
        constexpr size_t LogFileRuntimeSizeMax = 1024 * 1024;

        constexpr size_t LogLineMax = 512;

        constexpr char LogLevelLetters[LogLevelCount] = {'T', 'D', 'P', 'I', 'W', 'E'};

        std::mutex g_mutex;
        std::string g_path;
        std::atomic<LogLevel> g_level{LogLevel::Trace};
        IFileManager *g_files = nullptr;
        size_t g_size = 0;

        size_t FormatHeader(char *line, size_t lineSize, LogLevel level)
        {
            uint64_t current_time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();

            int written = SYSCON_SNPRINTF(line, lineSize, "|%c|%02" PRIu64 ":%02" PRIu64 ":%02" PRIu64 ".%03" PRIu64 "|%08X| ",
                                          LogLevelLetters[static_cast<size_t>(level)],
                                          (current_time_ms / 3600000) % 24,
                                          (current_time_ms / 60000) % 60,
                                          (current_time_ms / 1000) % 60,
                                          current_time_ms % 1000,
                                          (uint32_t)std::hash<std::thread::id>{}(std::this_thread::get_id()));

            return written < 0 ? 0 : std::min((size_t)written, lineSize - 1);
        }

        size_t AppendFormatted(char *line, size_t lineSize, size_t offset, const char *format, std::va_list args) SYSCON_PRINTF_FORMAT(4, 0);

        size_t AppendFormatted(char *line, size_t lineSize, size_t offset, const char *format, std::va_list args)
        {
            if (offset >= lineSize)
                return offset;

            const size_t space = lineSize - offset;
            int written = SYSCON_VSNPRINTF(&line[offset], space, format, args);
            if (written < 0)
                return offset;

            /* vsnprintf returns the length it would have written, not what it wrote: clamping to
               the former would append uninitialised stack bytes to the line. */
            return offset + std::min((size_t)written, space - 1);
        }

        /* The file is reopened per line on purpose: holding a write handle on log.txt for the
           process lifetime blocks every other reader of it -- the console-side tooling that streams
           the log, and anything pulling it off the SD card while sys-con runs. */
        void WriteToFile(const char *text, size_t length)
        {
            std::lock_guard<std::mutex> lock(g_mutex);

            if (g_files == nullptr)
                return;

            if (g_size + length > LogFileRuntimeSizeMax)
            {
                g_files->remove(g_path);
                g_size = 0;
            }

            auto file = g_files->open(g_path, static_cast<OpenFlags>(OpenFlags_Write | OpenFlags_Append));
            if (file && file->is_open())
                g_size += file->write(text, length);
        }
    } // namespace

    LogFile::LogFile(IFileManager &files, const std::string &path)
    {
        std::lock_guard<std::mutex> lock(g_mutex);

        g_path = path;
        g_files = &files;

        g_files->create_directories(g_path.substr(0, g_path.find_last_of('/')));

        if (g_files->file_size(g_path) >= LogFileStartSizeMax)
            g_files->remove(g_path);

        g_size = g_files->file_size(g_path);
    }

    LogFile::~LogFile()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_files = nullptr;
    }

    void SetLogLevel(LogLevel level)
    {
        g_level = level;
    }

    bool IsLogEnabled(LogLevel level)
    {
        return level >= g_level;
    }

    void Log(LogLevel level, const char *format, std::va_list args)
    {
        if (!IsLogEnabled(level))
            return;

        char line[LogLineMax];

        size_t length = FormatHeader(line, sizeof(line) - 1, level);
        length = AppendFormatted(line, sizeof(line) - 1, length, format, args);
        line[length++] = '\n';

        WriteToFile(line, length);
    }

    void LogBuffer(LogLevel level, const uint8_t *buffer, size_t size)
    {
        if (!IsLogEnabled(level))
            return;

        char line[LogLineMax];

        size_t start_offset = FormatHeader(line, sizeof(line) - 1, level);

        const size_t space = sizeof(line) - 1 - start_offset;
        int written = SYSCON_SNPRINTF(&line[start_offset], space, "Buffer (%zu): \n", size);
        if (written > 0)
            WriteToFile(line, start_offset + std::min((size_t)written, space - 1));

        for (size_t i = 0; i < size; i += 16)
        {
            size_t length = start_offset;
            for (size_t k = 0; k < std::min((size_t)16, size - i); k++)
                length += SYSCON_SNPRINTF(&line[length], sizeof(line) - 1 - length, "%02X ", buffer[i + k]);

            line[length++] = '\n';
            WriteToFile(line, length);
        }
    }

#define DEFINE_LOG_FUNCTION(name, level) \
    void name(const char *format, ...)   \
    {                                    \
        std::va_list args;               \
        va_start(args, format);          \
        Log(LogLevel::level, format, args); \
        va_end(args);                    \
    }

    DEFINE_LOG_FUNCTION(LogTrace, Trace)
    DEFINE_LOG_FUNCTION(LogDebug, Debug)
    DEFINE_LOG_FUNCTION(LogPerf, Perf)
    DEFINE_LOG_FUNCTION(LogInfo, Info)
    DEFINE_LOG_FUNCTION(LogWarning, Warning)
    DEFINE_LOG_FUNCTION(LogError, Error)
#undef DEFINE_LOG_FUNCTION

    void Logger::Log(LogLevel level, const char *format, ...)
    {
        std::va_list args;
        va_start(args, format);
        syscon::Log(level, format, args);
        va_end(args);
    }

    void Logger::LogBuffer(LogLevel level, const uint8_t *buffer, size_t size)
    {
        syscon::LogBuffer(level, buffer, size);
    }

    bool Logger::IsEnabled(LogLevel level)
    {
        return IsLogEnabled(level);
    }
} // namespace syscon
