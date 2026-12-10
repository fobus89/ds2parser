#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

#include "file_reader.hpp"

namespace obsp
{
// 2. ИМЕНА — первая запись начинается на байте 29.
// Смещение   Поле           Значение первой записи           Размер поля
// +0..7      hash           0x6642290F439403C3                   8 байт
// +8..11     length         27                                   4 байта
// +12..38    text           "sh_plinth/plinth_animations"       27 байт
// Итого за любое имя:                                     12 + length байт.
struct NameEntry
{
    std::uint64_t hash = 0;
    std::string name;

    NameEntry(FileReader &r, std::uint32_t maxNameLength)
    {
        hash = r.read_le<std::uint64_t>();

        const auto len = r.read_le<std::uint32_t>();
        if (len > maxNameLength)
            throw std::runtime_error("OBSP: длина имени " + std::to_string(len) +
                                     " больше maxNameLength " + std::to_string(maxNameLength));

        name = r.next_string(len);
    }
};
} // namespace obsp
