#pragma once

#include <array>
#include <cstdint>

#include "file_reader.hpp"

namespace manifest
{
// 1. НАЧАЛО ФАЙЛА
// Смещение    Поле            Значение                        Размер
// 0..3        version         13                              4 байта
// 4..43       unknown         парсер пропускает              40 байт
// 44..47      pathCount       45                              4 байта
// 48..51      unknown         45 в этом файле                 4 байта
// Итого до первой записи пути:                               52 байта.
struct Header
{
    static constexpr std::size_t kSize = 52;

    std::uint32_t version = 0;
    std::array<std::uint8_t, 40> unknown1{}; // назначение не установлено
    std::uint32_t pathCount = 0;
    std::uint32_t unknown2 = 0;              // в изученном файле равно pathCount

    explicit Header(FileReader &r)
    {
        version = r.read_le<std::uint32_t>();
        r.read(unknown1);
        pathCount = r.read_le<std::uint32_t>();
        unknown2 = r.read_le<std::uint32_t>();
    }
};
} // namespace manifest
