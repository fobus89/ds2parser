#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "file_reader.hpp"
#include "mapped_file.hpp"

#include "archive_entry.hpp"
#include "header.hpp"
#include "manifest_file.hpp"
#include "package_entry.hpp"
#include "path_entry.hpp"

namespace manifest
{
// Файл manifest.bin целиком: открывает, разбирает и даёт доступ к данным.
//
//   const manifest::Manifest m{"path/to/manifest.bin"};
//   if (const auto *pkg = m.findPackage(record.packageId))
//       if (const auto *archive = m.archive(*pkg))
//           std::println("{} в {}", m.path(*pkg).path, archive->fileName());
class Manifest
{
public:
    explicit Manifest(const std::filesystem::path &path)
        : parsed_{parse(MappedFile{path})}
    {
        packageById_.reserve(parsed_.packages.size());
        for (std::size_t i = 0; i < parsed_.packages.size(); ++i)
            packageById_.emplace(parsed_.packages[i].packageId, i); // при повторе ID остаётся первый
    }

    // --- разобранные части ----------------------------------------------

    [[nodiscard]] const Header &header() const noexcept { return parsed_.header; }
    [[nodiscard]] const std::vector<PathEntry> &paths() const noexcept { return parsed_.paths; }
    [[nodiscard]] const std::vector<ArchiveEntry> &archives() const noexcept { return parsed_.archives; }
    [[nodiscard]] const std::vector<PackageEntry> &packages() const noexcept { return parsed_.packages; }

    // --- поиск ----------------------------------------------------------

    // пакет по ID (например, RecordEntry::packageId из scripts.obsp), или nullptr
    [[nodiscard]] const PackageEntry *findPackage(std::uint16_t packageId) const
    {
        const auto it = packageById_.find(packageId);
        return it == packageById_.end() ? nullptr : &parsed_.packages[it->second];
    }

    // пакет по имени, например "death", или nullptr
    [[nodiscard]] const PackageEntry *findPackage(std::string_view name) const
    {
        const auto it = std::ranges::find(parsed_.packages, name, &PackageEntry::name);
        return it == parsed_.packages.end() ? nullptr : &*it;
    }

    // путь пакета; бросает исключение, если индекс вне списка
    [[nodiscard]] const PathEntry &path(const PackageEntry &pkg) const
    {
        if (pkg.pathIndex >= parsed_.paths.size())
            throw std::out_of_range("manifest: у пакета " + pkg.name + " pathIndex=" +
                                    std::to_string(pkg.pathIndex) + ", а путей " + std::to_string(parsed_.paths.size()));
        return parsed_.paths[pkg.pathIndex];
    }

    // архив пакета, или nullptr, если пакет ни в одном архиве (archiveId == kNoArchive)
    [[nodiscard]] const ArchiveEntry *archive(const PackageEntry &pkg) const
    {
        if (!pkg.inArchive())
            return nullptr;
        if (pkg.archiveId >= parsed_.archives.size())
            throw std::out_of_range("manifest: у пакета " + pkg.name + " archiveId=" +
                                    std::to_string(pkg.archiveId) + ", а архивов " + std::to_string(parsed_.archives.size()));
        return &parsed_.archives[pkg.archiveId];
    }

    // первый байт после пакетов: дальше в файле идут BOD-объекты
    [[nodiscard]] std::size_t tailOffset() const noexcept { return parsed_.tailOffset; }

private:
    // Всё копируется в свои структуры, поэтому файл после разбора не нужен.
    static ManifestFile parse(const MappedFile &file)
    {
        FileReader r{file};
        return ManifestFile{r};
    }

    ManifestFile parsed_;
    std::unordered_map<std::uint16_t, std::size_t> packageById_;
};
} // namespace manifest
