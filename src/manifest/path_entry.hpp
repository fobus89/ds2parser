#pragma once

#include <cstdint>
#include <string>

#include "file_reader.hpp"

namespace manifest
{
// 2. ПУТИ — первая запись начинается на байте 52.
// Смещения относительно начала каждой записи:
// +0..7       pathHash        хеш текста пути                 8 байт
// +8..11      length          длина текста L                  4 байта
// +12...      text            сам путь                        L байт
// Итого за одну запись:                                  12 + L байт.
// Первый путь пустой: L = 0.
struct PathEntry
{
    std::uint64_t hash = 0;
    std::string path;

    explicit PathEntry(FileReader &r)
    {
        hash = r.read_le<std::uint64_t>();
        const auto len = r.read_le<std::uint32_t>();
        path = r.next_string(len);
    }
};
} // namespace manifest
