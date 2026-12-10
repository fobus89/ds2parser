#pragma once

#include <cstdint>
#include <vector>

#include "archive_entry.hpp"
#include "file_reader.hpp"
#include "header.hpp"
#include "package_entry.hpp"
#include "path_entry.hpp"

namespace manifest
{
// Весь manifest.bin: заголовок, пути, архивы, пакеты — подряд, один за другим.
// После пакетов в файле идут ещё BOD-объекты (начинаются с "BOD"),
// их разметка пока не известна — с какого байта они начинаются, лежит в tailOffset.
struct ManifestFile
{
    Header header;
    std::vector<PathEntry> paths;
    std::vector<ArchiveEntry> archives;
    std::vector<PackageEntry> packages;
    std::size_t tailOffset = 0; // первый байт после пакетов

    explicit ManifestFile(FileReader &r)
        : header{r}
    {
        // 2. Пути
        paths.reserve(header.pathCount);
        for (std::uint32_t i = 0; i < header.pathCount; ++i)
            paths.emplace_back(r);

        // 3. Архивы
        const auto archiveCount = r.read_le<std::uint32_t>();
        archives.reserve(archiveCount);
        for (std::uint32_t i = 0; i < archiveCount; ++i)
            archives.emplace_back(r);

        // 4. Пакеты
        const auto packageCount = r.read_le<std::uint32_t>();
        packages.reserve(packageCount);
        for (std::uint32_t i = 0; i < packageCount; ++i)
            packages.emplace_back(r);

        tailOffset = r.tell();
    }
};
} // namespace manifest
