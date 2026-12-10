#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "archive.hpp"
#include "manifest.hpp"
#include "package.hpp"
#include "resource_entry.hpp"
#include "resource_kind.hpp"

namespace upak
{
    // Ресурс, найденный по имени из описания (Visual или часть из AttachVisuals).
    struct FoundResource
    {
        const manifest::PackageEntry *package = nullptr;
        const Package *opened = nullptr;
        const ResourceEntry *entry = nullptr;
        ResourceKind kind = ResourceKind::Raw;

        [[nodiscard]] std::span<const unsigned char> data() const { return opened->data(*entry); }
    };

    // media.upak вместе с manifest.bin: открывает пакеты и ищет в них ресурсы.
    //
    //   upak::Media media{"media.upak", manifest};
    //   for (const auto &r : media.resolve("armor/base_bodya", *entry.package))
    //       std::println("{} {} байт", upak::kindName(r.kind), r.entry->size);
    //
    // Открытые пакеты кэшируются: повторное открытие и распаковка не повторяются.
    // Media хранит ссылку на manifest — он должен жить дольше.
    class Media
    {
    public:
        static constexpr std::uint8_t kMediaArchiveId = 0; // archives()[0] == "media"

        Media(const std::filesystem::path &upakPath, const manifest::Manifest &manifest,
              std::uint8_t archiveId = kMediaArchiveId)
            : archive_{upakPath}, manifest_{manifest}, archiveId_{archiveId}
        {
        }

        // открыть пакет (один раз; дальше — из кэша)
        [[nodiscard]] const Package &package(const manifest::PackageEntry &pkg)
        {
            if (!pkg.inArchive())
                throw std::runtime_error("upak: пакет " + pkg.name + " не лежит ни в одном архиве");
            if (pkg.archiveId != archiveId_)
                throw std::runtime_error("upak: пакет " + pkg.name + " лежит в другом архиве (" +
                                         std::to_string(pkg.archiveId) + ")");

            auto it = opened_.find(pkg.packageId);
            if (it == opened_.end())
                it = opened_.emplace(pkg.packageId, std::make_unique<Package>(archive_.package(pkg.archiveOffset))).first;
            return *it->second;
        }

        // Найти ресурсы по имени из описания.
        //   "death"            — ресурс в пакете самого описания (owner)
        //   "armor/base_bodya" — ресурс base_bodya в пакете armor
        // Возвращает все ресурсы с этим именем (BOD, меш, LOC...) с их типом.
        [[nodiscard]] std::vector<FoundResource> resolve(std::string_view name, const manifest::PackageEntry &owner)
        {
            const manifest::PackageEntry *pkg = &owner;
            std::string_view resource = name;
            if (const auto slash = name.find('/'); slash != std::string_view::npos)
            {
                pkg = manifest_.findPackage(name.substr(0, slash));
                if (!pkg)
                    throw std::runtime_error("upak: нет пакета " + std::string(name.substr(0, slash)) + " для " +
                                             std::string(name));
                resource = name.substr(slash + 1);
            }

            const auto &opened = package(*pkg);
            std::vector<FoundResource> out;
            for (const auto *entry : opened.find(resource))
                out.push_back({pkg, &opened, entry, opened.kind(*entry)});
            return out;
        }

        [[nodiscard]] std::size_t openedCount() const noexcept { return opened_.size(); }

    private:
        Archive archive_;
        const manifest::Manifest &manifest_;
        std::uint8_t archiveId_ = kMediaArchiveId;
        std::unordered_map<std::uint16_t, std::unique_ptr<Package>> opened_;
    };
} // namespace upak
