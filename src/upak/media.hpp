#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "archive.hpp"
#include "manifest.hpp"
#include "name_hash.hpp"
#include "package.hpp"
#include "package_header.hpp"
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

        [[nodiscard]] const manifest::Manifest &manifest() const noexcept { return manifest_; }

        // лежит ли пакет в этом архиве
        [[nodiscard]] bool holds(const manifest::PackageEntry &pkg) const noexcept
        {
            return pkg.inArchive() && pkg.archiveId == archiveId_;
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

        // Ресурс с этим именем и этого типа в пакете; nullopt — нет.
        // Пакеты не из этого архива пропускаются (nullopt), а не ошибка: так удобнее искать по списку пакетов.
        [[nodiscard]] std::optional<FoundResource> find(const manifest::PackageEntry &pkg, std::string_view name,
                                                        ResourceKind kind)
        {
            if (!holds(pkg))
                return std::nullopt;
            const auto &opened = package(pkg);
            for (const auto *entry : opened.find(name))
                if (const auto k = opened.kind(*entry); k == kind)
                    return FoundResource{&pkg, &opened, entry, k};
            return std::nullopt;
        }

        // зависимости пакета из manifest.bin (PackageEntry::dependencies), которые лежат в этом архиве
        [[nodiscard]] std::vector<const manifest::PackageEntry *> dependencies(const manifest::PackageEntry &pkg) const
        {
            std::vector<const manifest::PackageEntry *> out;
            for (const auto id : pkg.dependencies)
                if (const auto *dep = manifest_.findPackage(id); dep && holds(*dep))
                    out.push_back(dep);
            return out;
        }

        // Все пакеты архива, в которых есть ресурс с таким именем, — по индексу всего архива.
        // Индекс (хеш имени → пакет) строится один раз при первом вызове: у каждого пакета
        // читаются только заголовок и список хешей, сами пакеты не открываются и не распаковываются.
        [[nodiscard]] std::vector<const manifest::PackageEntry *> packagesWith(std::string_view resourceName)
        {
            if (index_.empty())
                buildIndex();
            const auto hash = resourceNameHash(resourceName);
            const auto [first, last] = std::ranges::equal_range(index_, hash, {}, &IndexEntry::hash);
            std::vector<const manifest::PackageEntry *> out;
            for (const auto &entry : std::ranges::subrange(first, last))
                if (out.empty() || out.back() != entry.package)
                    out.push_back(entry.package);
            return out;
        }

        // Закрыть все открытые пакеты и освободить распакованные данные (индекс архива остаётся).
        // После этого все Package и FoundResource, полученные раньше, недействительны.
        void releasePackages() noexcept { opened_.clear(); }

        [[nodiscard]] std::size_t indexSize() const noexcept { return index_.size(); }
        [[nodiscard]] std::size_t openedCount() const noexcept { return opened_.size(); }

        // сколько распакованных байт держат все открытые пакеты
        [[nodiscard]] std::size_t cachedBytes() const noexcept
        {
            std::size_t n = 0;
            for (const auto &[id, pkg] : opened_)
                n += pkg->cachedBytes();
            return n;
        }

    private:
        struct IndexEntry
        {
            std::uint64_t hash = 0;
            const manifest::PackageEntry *package = nullptr;
        };

        void buildIndex()
        {
            for (const auto &pkg : manifest_.packages())
            {
                if (!holds(pkg))
                    continue;
                FileReader r{archive_.bytesFrom(pkg.archiveOffset)};
                const PackageHeader header{r};
                r.skip(std::size_t{header.referenceCount} * 8);
                for (std::uint32_t i = 0; i < header.resourceCount; ++i)
                    index_.push_back({r.read_le<std::uint64_t>(), &pkg});
            }
            // сортировка по хешу, внутри хеша — по порядку пакетов в manifest.bin
            std::ranges::sort(index_, [](const IndexEntry &a, const IndexEntry &b) {
                return a.hash != b.hash ? a.hash < b.hash : a.package < b.package;
            });
        }

        Archive archive_;
        const manifest::Manifest &manifest_;
        std::uint8_t archiveId_ = kMediaArchiveId;
        std::unordered_map<std::uint16_t, std::unique_ptr<Package>> opened_;
        std::vector<IndexEntry> index_; // отсортирован по хешу; пуст, пока не понадобился
    };
} // namespace upak
