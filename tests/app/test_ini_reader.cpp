/*
    Edge cases for the config parser: a final line with no trailing newline, a line longer
    than INI_MAX_LINE, CRLF and an empty file. All go through the real ConfigFile::LoadGlobal,
    which is what reads the file and hands it to inih.
*/
#include <gtest/gtest.h>

#include "Config.h"
#include "ini.h"
#include "mocks/MemoryFileManager.h"

#include <string>

namespace
{

    constexpr const char *kConfigPath = "/config.ini";

    syscon::GlobalConfig LoadFrom(const std::string &contents)
    {
        MemoryFileManager fileManager(contents);
        std::optional<syscon::GlobalConfig> config = syscon::ConfigFile(fileManager, kConfigPath).LoadGlobal();
        EXPECT_TRUE(config.has_value());
        return config.value_or(syscon::GlobalConfig{});
    }

} // namespace

TEST(IniReader, test_reads_ordinary_file)
{
    syscon::GlobalConfig config = LoadFrom("[global]\npolling_thread_priority=42\n");

    EXPECT_EQ(config.polling_thread_priority, 42);
}

TEST(IniReader, test_last_line_without_trailing_newline_is_not_dropped)
{
    // No '\n' after the final key. The old reader consumed it and then returned nullptr,
    // so the value never reached the handler.
    syscon::GlobalConfig config = LoadFrom("[global]\npolling_thread_priority=42");

    EXPECT_EQ(config.polling_thread_priority, 42);
}

TEST(IniReader, test_overlong_line_does_not_discard_rest_of_file)
{
    /*
        A comment line comfortably longer than INI_MAX_LINE. The old reader filled its
        buffer, returned nullptr, and inih read that as end-of-file, so every subsequent
        line was ignored. Splitting the line across two reads (as fgets does) keeps both
        halves comments and lets parsing continue.
    */
    const std::string overlong(INI_MAX_LINE * 2, ';');
    syscon::GlobalConfig config = LoadFrom("[global]\n" + overlong + "\npolling_thread_priority=42\n");

    EXPECT_EQ(config.polling_thread_priority, 42);
}

TEST(IniReader, test_blank_and_crlf_lines_are_tolerated)
{
    syscon::GlobalConfig config = LoadFrom("[global]\r\n\r\npolling_thread_priority=42\r\n\r\n");

    EXPECT_EQ(config.polling_thread_priority, 42);
}

TEST(IniReader, test_empty_file_yields_defaults)
{
    syscon::GlobalConfig defaults;
    syscon::GlobalConfig config = LoadFrom("");

    EXPECT_EQ(config.polling_thread_priority, defaults.polling_thread_priority);
}
