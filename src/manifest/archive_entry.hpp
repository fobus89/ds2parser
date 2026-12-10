#pragma once

#include <cstdint>
#include <string>

#include "file_reader.hpp"

namespace manifest
{
// 3. АРХИВЫ — идут сразу за путями (в изученном файле с байта 1586).
// +0..3       archiveCount    2                               4 байта  (читает ManifestFile)
//
// Каждая запись архива:
// +0          unknown         255 в обеих записях             1 байт
// +1..2       length          длина имени L                   2 байта
// +3...       name            имя архива                      L байт
// Итого за одну запись:                                   3 + L байт.
// Архив [0]: "media" → media.upak. Архив [1]: "maps" → maps.upak.
struct ArchiveEntry
{
    std::uint8_t unknown = 0;
    std::string name;

    explicit ArchiveEntry(FileReader &r)
    {
        unknown = r.read_le<std::uint8_t>();
        const auto len = r.read_le<std::uint16_t>();
        name = r.next_string(len);
    }

    // "media" -> "media.upak"
    [[nodiscard]] std::string fileName() const { return name + ".upak"; }
};
} // namespace manifest
