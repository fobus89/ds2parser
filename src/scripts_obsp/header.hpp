#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string_view>

#include "file_reader.hpp"

namespace obsp
{
// 1. ЗАГОЛОВОК — начинается на байте 0.
// Смещение   Поле           Значение                          Размер поля
// +0..4      magic          "OBSP\0"                             5 байт
// +5..8      version        10                                   4 байта
// +9..12     unknown        1                                    4 байта
// +13..16    recordCount    7862                                 4 байта
// +17..20    tableOffset    639206                               4 байта
// +21..24    symbolCount    15520                                4 байта
// +25..28    maxNameLength  74                                   4 байта
// Итого за заголовок:                                           29 байт.
struct Header
{
    static constexpr std::size_t kSize = 29;
    static constexpr std::string_view kMagic{"OBSP\0", 5};

    std::array<char, 5> magic{};
    std::uint32_t version = 0;
    std::uint32_t unknown = 0;
    std::uint32_t recordCount = 0;
    std::uint32_t tableOffset = 0;
    std::uint32_t symbolCount = 0;
    std::uint32_t maxNameLength = 0;

    explicit Header(FileReader &r)
    {
        const auto m = r.next(magic.size());
        std::memcpy(magic.data(), m.data(), magic.size());
        if (std::string_view{magic.data(), magic.size()} != kMagic)
            throw std::runtime_error("OBSP: неверная подпись файла");

        version = r.read_le<std::uint32_t>();
        unknown = r.read_le<std::uint32_t>();
        recordCount = r.read_le<std::uint32_t>();
        tableOffset = r.read_le<std::uint32_t>();
        symbolCount = r.read_le<std::uint32_t>();
        maxNameLength = r.read_le<std::uint32_t>();
    }

    // "OBSP" без завершающего нуля
    [[nodiscard]] std::string_view magicText() const noexcept { return {magic.data(), 4}; }
};
} // namespace obsp
