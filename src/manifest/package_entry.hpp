#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "file_reader.hpp"

namespace manifest
{
// 4. ПАКЕТЫ — идут сразу за архивами (в изученном файле с байта 1605).
// +0..3       packageCount    1926                            4 байта  (читает ManifestFile)
//
// Каждая запись пакета, пример — "death" (байт 2081):
// +0          nameLength      5                               1 байт
// +1..5       name            "death"                         5 байт
// +6..13      hash            0x8C882C7C958E9802              8 байт
// +14..15     packageId       10049  ← совпадает с RecordEntry::packageId
// +16..17     pathIndex       5 → paths[5] = "characters"     2 байта
// +18         dependencyCount 8                               1 байт
// +19..34     dependencies    8 ID пакетов по 2 байта        16 байт
// +35         unknown         1                               1 байт
// +36         archiveId       0 → media.upak, 255 → ни в одном архиве (тогда archiveOffset = 0)
//                                                             1 байт
// +37         unknown         0                               1 байт
// +38         unknown         1                               1 байт
// +39..46     archiveOffset   825704448                       8 байт
// Итого за любую запись: 26 + nameLength + 2 * dependencyCount байт.
struct PackageEntry
{
    static constexpr std::uint8_t kNoArchive = 255; // пакет не лежит ни в одном архиве

    std::string name;
    std::uint64_t hash = 0;
    std::uint16_t packageId = 0;
    std::uint16_t pathIndex = 0;              // индекс в Manifest::paths()
    std::vector<std::uint16_t> dependencies;  // ID других пакетов
    std::uint8_t unknown1 = 0;
    std::uint8_t archiveId = 0;               // индекс в Manifest::archives() или kNoArchive
    std::uint8_t unknown2 = 0;
    std::uint8_t unknown3 = 0;
    std::uint64_t archiveOffset = 0;          // смещение пакета внутри .upak

    [[nodiscard]] bool inArchive() const noexcept { return archiveId != kNoArchive; }

    explicit PackageEntry(FileReader &r)
    {
        const auto nameLength = r.read_le<std::uint8_t>();
        name = r.next_string(nameLength);
        hash = r.read_le<std::uint64_t>();
        packageId = r.read_le<std::uint16_t>();
        pathIndex = r.read_le<std::uint16_t>();

        const auto dependencyCount = r.read_le<std::uint8_t>();
        dependencies.reserve(dependencyCount);
        for (std::uint8_t i = 0; i < dependencyCount; ++i)
            dependencies.push_back(r.read_le<std::uint16_t>());

        unknown1 = r.read_le<std::uint8_t>();
        archiveId = r.read_le<std::uint8_t>();
        unknown2 = r.read_le<std::uint8_t>();
        unknown3 = r.read_le<std::uint8_t>();
        archiveOffset = r.read_le<std::uint64_t>();
    }
};
} // namespace manifest
