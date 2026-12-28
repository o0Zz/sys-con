#pragma once

#include "IFileManager.h"

#include <cstring>
#include <map>
#include <string>

/*
    An in-memory IFileManager, so config parsing can be exercised against exact file
    contents without touching disk. StdFileManager is fine for reading the real shipped
    config.ini, but it can't express the edge cases (a file with no trailing newline, a
    line longer than INI_MAX_LINE) that the reader has to get right.
*/
class MemoryFile final : public syscon::IFile
{
public:
    MemoryFile(std::string *contents, bool append)
        : m_contents(contents), m_offset(append ? contents->size() : 0)
    {
    }

    std::size_t Read(void *buffer, std::size_t bytes) noexcept override
    {
        if (buffer == nullptr || bytes == 0 || m_offset >= m_contents->size())
            return 0;

        const std::size_t count = std::min(bytes, m_contents->size() - m_offset);
        std::memcpy(buffer, m_contents->data() + m_offset, count);
        m_offset += count;
        return count;
    }

    std::size_t Write(const void *buffer, std::size_t bytes) noexcept override
    {
        if (buffer == nullptr || bytes == 0)
            return 0;

        m_contents->append(static_cast<const char *>(buffer), bytes);
        m_offset = m_contents->size();
        return bytes;
    }

private:
    std::string *m_contents;
    std::size_t m_offset;
};

class MemoryFileManager final : public syscon::IFileManager
{
public:
    explicit MemoryFileManager(std::string contents) { m_files["/config.ini"] = std::move(contents); }

    std::unique_ptr<syscon::IFile> Open(const std::string &path, syscon::OpenMode mode) override
    {
        auto it = m_files.find(path);
        if (it == m_files.end())
        {
            if (mode == syscon::OpenMode::Read)
                return nullptr;

            it = m_files.emplace(path, std::string()).first;
        }

        return std::make_unique<MemoryFile>(&it->second, mode == syscon::OpenMode::Append);
    }

    bool CreateDirectories(const std::string &) override { return true; }

    bool Remove(const std::string &path) override { return m_files.erase(path) > 0; }

    std::uintmax_t FileSize(const std::string &path) const override
    {
        auto it = m_files.find(path);
        return it == m_files.end() ? 0 : it->second.size();
    }

private:
    std::map<std::string, std::string> m_files;
};
