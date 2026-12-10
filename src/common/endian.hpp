#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <climits>
#include <cstring>
#include <limits>

static_assert(CHAR_BIT == 8, "byte must be 8 bits");

static_assert(sizeof(std::uint8_t) == 1);
static_assert(sizeof(std::uint16_t) == 2);
static_assert(sizeof(std::uint32_t) == 4);
static_assert(sizeof(std::uint64_t) == 8);

static_assert(sizeof(std::int8_t) == 1);
static_assert(sizeof(std::int16_t) == 2);
static_assert(sizeof(std::int32_t) == 4);
static_assert(sizeof(std::int64_t) == 8);

#ifdef __SIZEOF_INT128__
static_assert(sizeof(unsigned __int128) == 16);
static_assert(sizeof(__int128) == 16);
#endif

static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

// ===== Концепты =====
template <class T>
concept UnsignedInt =
    std::same_as<T, std::uint8_t> || std::same_as<T, std::uint16_t> ||
    std::same_as<T, std::uint32_t> || std::same_as<T, std::uint64_t>
#ifdef __SIZEOF_INT128__
    || std::same_as<T, unsigned __int128>
#endif
    ;

template <class T>
concept SignedInt =
    std::same_as<T, std::int8_t> || std::same_as<T, std::int16_t> ||
    std::same_as<T, std::int32_t> || std::same_as<T, std::int64_t>
#ifdef __SIZEOF_INT128__
    || std::same_as<T, __int128>
#endif
    ;

template <class T>
concept FloatType = std::same_as<T, float> || std::same_as<T, double>;

// ===== Справочник знаковый -> беззнаковый =====
template <class T>
struct unsigned_of;
template <>
struct unsigned_of<std::int8_t>
{
    using type = std::uint8_t;
};
template <>
struct unsigned_of<std::int16_t>
{
    using type = std::uint16_t;
};
template <>
struct unsigned_of<std::int32_t>
{
    using type = std::uint32_t;
};
template <>
struct unsigned_of<std::int64_t>
{
    using type = std::uint64_t;
};
#ifdef __SIZEOF_INT128__
template <>
struct unsigned_of<__int128>
{
    using type = unsigned __int128;
};
#endif

// ===== Разворот байтов =====
template <UnsignedInt T>
constexpr T byteswap_any(T v) noexcept
{
#ifdef __SIZEOF_INT128__
    if constexpr (std::same_as<T, unsigned __int128>)
    {
        auto lo = static_cast<std::uint64_t>(v);
        auto hi = static_cast<std::uint64_t>(v >> 64);
        return (static_cast<T>(std::byteswap(lo)) << 64) | static_cast<T>(std::byteswap(hi));
    }
    else
#endif
    {
        return std::byteswap(v);
    }
}

// ===== Чтение =====
template <UnsignedInt T, bool is_big, std::size_t Offset = 0>
inline T readU(const unsigned char *data) noexcept
{
    T value;
    std::memcpy(&value, data + Offset, sizeof(T));
    constexpr bool native_big = (std::endian::native == std::endian::big);
    if constexpr (sizeof(T) > 1 && is_big != native_big)
    {
        value = byteswap_any(value);
    }
    return value;
}

template <SignedInt T, bool is_big, std::size_t Offset = 0>
inline T readI(const unsigned char *data) noexcept
{
    using U = typename unsigned_of<T>::type;
    static_assert(sizeof(U) == sizeof(T));
    return std::bit_cast<T>(readU<U, is_big, Offset>(data));
}

template <FloatType T, bool is_big, std::size_t Offset = 0>
inline T readF(const unsigned char *data) noexcept
{
    using U = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
    static_assert(sizeof(U) == sizeof(T));
    return std::bit_cast<T>(readU<U, is_big, Offset>(data));
}

// ===== Общее чтение по типу =====
template <class T>
concept Scalar = UnsignedInt<T> || SignedInt<T> || FloatType<T>;

template <Scalar T, bool is_big, std::size_t Offset = 0>
inline T readAny(const unsigned char *data) noexcept
{
    if constexpr (UnsignedInt<T>)
        return readU<T, is_big, Offset>(data);
    else if constexpr (SignedInt<T>)
        return readI<T, is_big, Offset>(data);
    else
        return readF<T, is_big, Offset>(data);
}

// ===== Little-endian =====
// Беззнаковые
template <std::size_t N = 0>
inline constexpr auto readU8LE = readU<std::uint8_t, false, N>;
template <std::size_t N = 0>
inline constexpr auto readU16LE = readU<std::uint16_t, false, N>;
template <std::size_t N = 0>
inline constexpr auto readU32LE = readU<std::uint32_t, false, N>;
template <std::size_t N = 0>
inline constexpr auto readU64LE = readU<std::uint64_t, false, N>;
// Знаковые
template <std::size_t N = 0>
inline constexpr auto readI8LE = readI<std::int8_t, false, N>;
template <std::size_t N = 0>
inline constexpr auto readI16LE = readI<std::int16_t, false, N>;
template <std::size_t N = 0>
inline constexpr auto readI32LE = readI<std::int32_t, false, N>;
template <std::size_t N = 0>
inline constexpr auto readI64LE = readI<std::int64_t, false, N>;
// Плавающая точка
template <std::size_t N = 0>
inline constexpr auto readF32LE = readF<float, false, N>;
template <std::size_t N = 0>
inline constexpr auto readF64LE = readF<double, false, N>;

// ===== Big-endian =====
template <std::size_t N = 0>
inline constexpr auto readU8BE = readU<std::uint8_t, true, N>;
template <std::size_t N = 0>
inline constexpr auto readU16BE = readU<std::uint16_t, true, N>;
template <std::size_t N = 0>
inline constexpr auto readU32BE = readU<std::uint32_t, true, N>;
template <std::size_t N = 0>
inline constexpr auto readU64BE = readU<std::uint64_t, true, N>;

template <std::size_t N = 0>
inline constexpr auto readI8BE = readI<std::int8_t, true, N>;
template <std::size_t N = 0>
inline constexpr auto readI16BE = readI<std::int16_t, true, N>;
template <std::size_t N = 0>
inline constexpr auto readI32BE = readI<std::int32_t, true, N>;
template <std::size_t N = 0>
inline constexpr auto readI64BE = readI<std::int64_t, true, N>;

template <std::size_t N = 0>
inline constexpr auto readF32BE = readF<float, true, N>;
template <std::size_t N = 0>
inline constexpr auto readF64BE = readF<double, true, N>;

#ifdef __SIZEOF_INT128__
template <std::size_t N = 0>
inline constexpr auto readU128LE = readU<unsigned __int128, false, N>;
template <std::size_t N = 0>
inline constexpr auto readU128BE = readU<unsigned __int128, true, N>;
template <std::size_t N = 0>
inline constexpr auto readI128LE = readI<__int128, false, N>;
template <std::size_t N = 0>
inline constexpr auto readI128BE = readI<__int128, true, N>;
#endif