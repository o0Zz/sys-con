#pragma once
#include "IFileManager.h"
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>

// The host tests drive this implementation too (tests/app/test_config_store.cpp reads the
// shipped config.ini through it), and MSVC spells POSIX mkdir differently and without a mode.
#ifdef _WIN32
    #include <direct.h>
    #define syscon_mkdir(path) ::_mkdir(path)
#else
    #define syscon_mkdir(path) ::mkdir(path, 0777)
#endif

namespace syscon
{
    class StdFile final : public IFile
    {
    public:
        explicit StdFile(std::FILE *file)
            : m_file(file)
        {
        }

        ~StdFile() override
        {
            std::fclose(m_file);
        }

        StdFile(const StdFile &) = delete;
        StdFile &operator=(const StdFile &) = delete;

        std::size_t Read(void *buffer, std::size_t bytes) noexcept override
        {
            if (!buffer || bytes == 0)
                return 0;

            return std::fread(buffer, 1, bytes, m_file);
        }

        std::size_t Write(const void *buffer, std::size_t bytes) noexcept override
        {
            if (!buffer || bytes == 0)
                return 0;

            return std::fwrite(buffer, 1, bytes, m_file);
        }

    private:
        std::FILE *m_file;
    };

    class StdFileManager final : public IFileManager
    {
    public:
        ~StdFileManager() override = default;

        std::unique_ptr<IFile> Open(const std::string &path, OpenMode mode) override
        {
            std::FILE *file = std::fopen(path.c_str(), mode == OpenMode::Append ? "ab" : "rb");
            if (file == nullptr)
                return nullptr;

            return std::make_unique<StdFile>(file);
        }

        bool CreateDirectories(const std::string &dir) override
        {
            for (std::size_t slash = dir.find('/', 1); slash != std::string::npos; slash = dir.find('/', slash + 1))
                syscon_mkdir(dir.substr(0, slash).c_str());

            return syscon_mkdir(dir.c_str()) == 0 || errno == EEXIST;
        }

        bool Remove(const std::string &path) override
        {
            return std::remove(path.c_str()) == 0;
        }

        std::uintmax_t FileSize(const std::string &path) const override
        {
            struct stat info;
            if (::stat(path.c_str(), &info) != 0)
                return 0;

            return static_cast<std::uintmax_t>(info.st_size);
        }
    };
} // namespace syscon
