#pragma once

#include <cstdint>

#include "file_reader.hpp"

namespace world
{
    // Где в worlds.bin лежит один BOD-документ: смещение от начала файла и длина.
    struct Span
    {
        std::uint32_t offset = 0;
        std::uint32_t size = 0;

        Span() = default;

        explicit Span(FileReader &r)
        {
            offset = r.read_le<std::uint32_t>();
            size = r.read_le<std::uint32_t>();
        }
    };
} // namespace world
