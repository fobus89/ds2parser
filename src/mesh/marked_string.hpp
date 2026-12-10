#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

#include "file_reader.hpp"

namespace mesh
{
    // Строка внутри меша: маркер FF, u16 длина, текст (так же записана строка в BOD).
    [[nodiscard]] inline std::string readMarkedString(FileReader &r)
    {
        if (r.read_le<std::uint8_t>() != 0xFF)
            throw std::runtime_error("MESH: у строки нет маркера FF (позиция " + std::to_string(r.tell() - 1) + ")");
        const auto length = r.read_le<std::uint16_t>();
        return std::string(r.next_string(length));
    }
} // namespace mesh
