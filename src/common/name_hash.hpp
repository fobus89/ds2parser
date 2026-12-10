#pragma once

#include <array>
#include <cstdint>
#include <string_view>

// Хеш имён ресурсов игры: отражённый CRC-64, полином 0xD0AB0F0002C00600,
// начальное значение и финальный XOR — все единицы.
// Проверено на настоящих файлах: им считаются fullHash, nameHash и resourceHash
// записей scripts.obsp, хеши имён пакетов в manifest.bin и хеши ресурсов в .obp.
//
//   nameHash("Death")         — имя как есть
//   resourceNameHash("Death") — то же, но в нижнем регистре: так ищутся ресурсы

namespace name_hash_detail
{
    inline constexpr std::uint64_t kPolynomial = 0xD0AB0F0002C00600ull;

    consteval std::array<std::uint64_t, 256> makeTable()
    {
        std::array<std::uint64_t, 256> table{};
        for (std::uint64_t i = 0; i < 256; ++i)
        {
            std::uint64_t crc = i;
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1) ? kPolynomial : 0);
            table[i] = crc;
        }
        return table;
    }

    inline constexpr auto kTable = makeTable();

    constexpr unsigned char toLower(unsigned char c) noexcept
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
    }

    constexpr std::uint64_t crc(std::string_view text, bool lower) noexcept
    {
        std::uint64_t v = ~std::uint64_t{0};
        for (const char ch : text)
        {
            auto c = static_cast<unsigned char>(ch);
            if (lower)
                c = toLower(c);
            v = kTable[(v ^ c) & 0xFF] ^ (v >> 8);
        }
        return ~v;
    }
} // namespace name_hash_detail

[[nodiscard]] constexpr std::uint64_t nameHash(std::string_view text) noexcept
{
    return name_hash_detail::crc(text, false);
}

[[nodiscard]] constexpr std::uint64_t resourceNameHash(std::string_view text) noexcept
{
    return name_hash_detail::crc(text, true);
}

// хеш пакета "death" из manifest.bin
static_assert(nameHash("death") == 0x8C882C7C958E9802ull);
static_assert(resourceNameHash("Death") == nameHash("death"));
