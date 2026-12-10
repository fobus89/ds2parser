#pragma once

#if !defined(_WIN32)
#error "mapped_file_windows.hpp is Windows-only, include mapped_file.hpp instead"
#endif

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <system_error>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

class MappedFile
{
public:
    MappedFile() noexcept = default;

    explicit MappedFile(const std::filesystem::path &path)
    {
        HandleGuard file{::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                       OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
        if (file.h == INVALID_HANDLE_VALUE)
            throw_last_error("CreateFileW");

        LARGE_INTEGER sz{};
        if (!::GetFileSizeEx(file.h, &sz))
            throw_last_error("GetFileSizeEx");

        if (static_cast<std::uint64_t>(sz.QuadPart) > SIZE_MAX)
            throw std::system_error(ERROR_FILE_TOO_LARGE, std::system_category(), "GetFileSizeEx");

        const auto size = static_cast<std::size_t>(sz.QuadPart);
        if (size == 0)
            return;

        HandleGuard mapping{::CreateFileMappingW(file.h, nullptr, PAGE_READONLY, 0, 0, nullptr)};
        if (!mapping.h)
            throw_last_error("CreateFileMappingW");

        void *p = ::MapViewOfFile(mapping.h, FILE_MAP_READ, 0, 0, 0);
        if (!p)
            throw_last_error("MapViewOfFile");

        // view keeps the mapping alive, handles can be closed right away
        data_ = static_cast<const unsigned char *>(p);
        size_ = size;
    }

    ~MappedFile() { unmap(); }

    MappedFile(const MappedFile &) = delete;
    MappedFile &operator=(const MappedFile &) = delete;

    MappedFile(MappedFile &&o) noexcept
        : data_(std::exchange(o.data_, nullptr)), size_(std::exchange(o.size_, 0)) {}

    MappedFile &operator=(MappedFile &&o) noexcept
    {
        if (this != &o)
        {
            unmap();
            data_ = std::exchange(o.data_, nullptr);
            size_ = std::exchange(o.size_, 0);
        }
        return *this;
    }

    [[nodiscard]] const unsigned char *data() const noexcept { return data_; }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] std::span<const unsigned char> bytes() const noexcept { return {data_, size_}; }

private:
    struct HandleGuard
    {
        HANDLE h;

        explicit HandleGuard(HANDLE handle) noexcept : h(handle) {}

        ~HandleGuard()
        {
            if (h && h != INVALID_HANDLE_VALUE)
                ::CloseHandle(h);
        }

        HandleGuard(const HandleGuard &) = delete;
        HandleGuard &operator=(const HandleGuard &) = delete;
    };

    [[noreturn]] static void throw_last_error(const char *what)
    {
        throw std::system_error(static_cast<int>(::GetLastError()), std::system_category(), what);
    }

    void unmap() noexcept
    {
        if (!data_)
            return;
        ::UnmapViewOfFile(data_);
        data_ = nullptr;
        size_ = 0;
    }

    const unsigned char *data_ = nullptr;
    std::size_t size_ = 0;
};
