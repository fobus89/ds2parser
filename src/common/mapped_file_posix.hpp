#pragma once

#if defined(_WIN32)
#error "mapped_file_posix.hpp is POSIX-only, include mapped_file.hpp instead"
#endif

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

class MappedFile
{
public:
    MappedFile() noexcept = default;

    explicit MappedFile(const std::filesystem::path &path)
    {
        FdGuard fd{::open(path.c_str(), O_RDONLY | O_CLOEXEC)};
        if (fd.fd < 0)
            throw_errno("open");

        struct stat st{};
        if (::fstat(fd.fd, &st) != 0)
            throw_errno("fstat");

        // директория, устройство, pipe и т.п. — не обычный файл
        if (!S_ISREG(st.st_mode))
            throw std::system_error(S_ISDIR(st.st_mode) ? EISDIR : EINVAL,
                                    std::generic_category(), "not a regular file");

        if (static_cast<std::uint64_t>(st.st_size) > SIZE_MAX)
            throw std::system_error(EFBIG, std::generic_category(), "fstat");

        const auto size = static_cast<std::size_t>(st.st_size);
        if (size == 0)
            return;

        void *p = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd.fd, 0);
        if (p == MAP_FAILED)
            throw_errno("mmap");

        // без madvise: парсер прыгает по смещениям, MADV_SEQUENTIAL тут вредит

        // mapping stays valid after close(fd)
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
    struct FdGuard
    {
        int fd;

        explicit FdGuard(int f) noexcept : fd(f) {}

        ~FdGuard()
        {
            if (fd >= 0)
                ::close(fd);
        }

        FdGuard(const FdGuard &) = delete;
        FdGuard &operator=(const FdGuard &) = delete;
    };

    [[noreturn]] static void throw_errno(const char *what)
    {
        throw std::system_error(errno, std::generic_category(), what);
    }

    void unmap() noexcept
    {
        if (!data_)
            return;
        ::munmap(const_cast<unsigned char *>(data_), size_);
        data_ = nullptr;
        size_ = 0;
    }

    const unsigned char *data_ = nullptr;
    std::size_t size_ = 0;
};
