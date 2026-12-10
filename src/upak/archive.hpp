#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>

#include "mapped_file.hpp"
#include "package.hpp"

namespace upak
{
    // Архив .upak (media.upak, maps.upak): пакеты .obp лежат в нём подряд.
    // Где начинается пакет — PackageEntry::archiveOffset из manifest.bin.
    // Файл отображается в память целиком (7 ГБ — не проблема): читаются только
    // страницы открытых пакетов, без копирования.
    class Archive
    {
    public:
        explicit Archive(const std::filesystem::path &path) : file_{path} {}

        [[nodiscard]] std::size_t size() const noexcept { return file_.size(); }

        // байты архива от offset до конца; живут, пока жив архив
        [[nodiscard]] std::span<const unsigned char> bytesFrom(std::uint64_t offset) const
        {
            if (offset >= file_.size())
                throw std::out_of_range("upak: смещение пакета " + std::to_string(offset) + " за концом архива " +
                                        std::to_string(file_.size()));
            return file_.bytes().subspan(static_cast<std::size_t>(offset));
        }

        // пакет, начинающийся на offset; живёт, пока жив архив
        [[nodiscard]] Package package(std::uint64_t offset) const { return Package{bytesFrom(offset)}; }

    private:
        MappedFile file_;
    };
} // namespace upak
