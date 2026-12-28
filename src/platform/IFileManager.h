#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace syscon
{
    enum class OpenMode
    {
        Read,
        Append,
    };

    class IFile
    {
    public:
        virtual ~IFile() = default;

        virtual std::size_t Read(void *buffer, std::size_t bytes) noexcept = 0;
        virtual std::size_t Write(const void *buffer, std::size_t bytes) noexcept = 0;
    };

    class IFileManager
    {
    public:
        virtual ~IFileManager() = default;

        // Null when the file cannot be opened. Append creates it.
        virtual std::unique_ptr<IFile> Open(const std::string &path, OpenMode mode) = 0;

        virtual bool CreateDirectories(const std::string &dir) = 0;
        virtual bool Remove(const std::string &path) = 0;

        virtual std::uintmax_t FileSize(const std::string &path) const = 0;
    };

} // namespace syscon
