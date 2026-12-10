#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

#include "endian.hpp"
#include "mapped_file.hpp"

// Sequential reader over a byte range (usually a MappedFile).
// Non-owning: the MappedFile must outlive the reader.
class FileReader
{
public:
    FileReader() noexcept = default;

    explicit FileReader(std::span<const unsigned char> bytes) noexcept
        : data_(bytes.data()), size_(bytes.size()) {}

    explicit FileReader(const MappedFile &file) noexcept
        : FileReader(file.bytes()) {}

    FileReader(MappedFile &&) = delete; // temporary file would dangle

    // --- zero-copy -------------------------------------------------------

    // view of the next n bytes, advances position
    [[nodiscard]] std::span<const unsigned char> next(std::size_t n)
    {
        auto s = peek(n);
        pos_ += n;
        return s;
    }

    // view of the next n bytes, position unchanged
    [[nodiscard]] std::span<const unsigned char> peek(std::size_t n) const
    {
        require(n);
        return {data_ + pos_, n};
    }

    // view of the next n bytes as text, advances position
    [[nodiscard]] std::string_view next_string(std::size_t n)
    {
        auto s = next(n);
        return {reinterpret_cast<const char *>(s.data()), s.size()};
    }

    // --- copying ---------------------------------------------------------

    // fills out completely or throws
    void read(std::span<unsigned char> out)
    {
        auto s = next(out.size());
        if (!s.empty())
            std::memcpy(out.data(), s.data(), s.size());
    }

    // fills as much of out as is left, returns bytes copied
    std::size_t read_some(std::span<unsigned char> out) noexcept
    {
        const auto n = (std::min)(out.size(), remaining()); // скобки: защита от макроса min из windows.h
        if (n)
            std::memcpy(out.data(), data_ + pos_, n);
        pos_ += n;
        return n;
    }

    // POD value in native byte order (unaligned-safe)
    template <class T>
        requires std::is_trivially_copyable_v<T>
    [[nodiscard]] T read()
    {
        T v;
        std::memcpy(&v, next(sizeof(T)).data(), sizeof(T));
        return v;
    }

    // --- endian-aware (ints / float / double) ----------------------------

    template <Scalar T>
    [[nodiscard]] T read_le() { return readAny<T, false>(next(sizeof(T)).data()); }

    template <Scalar T>
    [[nodiscard]] T read_be() { return readAny<T, true>(next(sizeof(T)).data()); }

    template <Scalar T>
    [[nodiscard]] T peek_le() const { return readAny<T, false>(peek(sizeof(T)).data()); }

    template <Scalar T>
    [[nodiscard]] T peek_be() const { return readAny<T, true>(peek(sizeof(T)).data()); }

    // --- position --------------------------------------------------------

    void skip(std::size_t n)
    {
        require(n);
        pos_ += n;
    }

    void seek(std::size_t pos)
    {
        if (pos > size_)
            throw std::out_of_range("FileReader::seek past end: pos=" + std::to_string(pos) +
                                    " size=" + std::to_string(size_));
        pos_ = pos;
    }

    [[nodiscard]] std::size_t tell() const noexcept { return pos_; }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return size_ - pos_; }
    [[nodiscard]] bool eof() const noexcept { return pos_ == size_; }

private:
    void require(std::size_t n) const
    {
        // pos_ <= size_ always, so no overflow here
        if (n > size_ - pos_)
            throw std::out_of_range("FileReader: read past end: pos=" + std::to_string(pos_) +
                                    " need=" + std::to_string(n) +
                                    " size=" + std::to_string(size_));
    }

    const unsigned char *data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t pos_ = 0;
};
