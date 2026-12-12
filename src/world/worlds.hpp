#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "bod_document.hpp"
#include "file_reader.hpp"
#include "layer.hpp"
#include "mapped_file.hpp"
#include "region.hpp"
#include "span.hpp"
#include "world_entry.hpp"

namespace world
{
    // worlds.bin — миры игры: какие в них регионы и что в них расставлено.
    //
    //   const world::Worlds worlds{"game_data/worlds.bin"};
    //   for (const auto &entry : worlds.entries())
    //       for (const auto &region : worlds.regions(entry))
    //           std::println("{}: {} → пакет {}", entry.name, region.name, region.room);
    //
    // Файл:
    //   u16  версия   3
    //   u32  число миров   21 (world — первая зона, z2_world..z7_world, dlc1_world.., плюс тестовые)
    //   таблица: WorldEntry × число миров
    //   у каждого мира: описание (World), паспорта слоёв (Layer), регионы (WorldRegion), слои (RegionLayer)
    //   дальше — BOD-документы, на которые ссылается таблица (тот же формат, что в scripts.obsp)
    // В памяти остаётся только таблица; документы читаются по запросу прямо из отображённого файла.
    class Worlds
    {
    public:
        explicit Worlds(const std::filesystem::path &path) : file_{path}
        {
            FileReader r{file_.bytes()};
            version_ = r.read_le<std::uint16_t>();
            if (version_ != kVersion)
                throw std::runtime_error("worlds.bin: неизвестная версия " + std::to_string(version_));
            const auto count = r.read_le<std::uint32_t>();
            entries_.reserve(count);
            for (std::uint32_t i = 0; i < count; ++i)
                entries_.emplace_back(r);
        }

        [[nodiscard]] const std::vector<WorldEntry> &entries() const noexcept { return entries_; }

        // BOD-документ по месту в файле: описание мира, регион или слой
        [[nodiscard]] obsp::bod::Document document(Span span) const
        {
            const auto bytes = file_.bytes();
            if (std::size_t{span.offset} + span.size > bytes.size())
                throw std::runtime_error("worlds.bin: документ выходит за конец файла");
            FileReader r{bytes.subspan(span.offset, span.size)};
            return obsp::bod::Document::parse(r);
        }

        // регионы мира в порядке файла
        [[nodiscard]] std::vector<Region> regions(const WorldEntry &entry) const
        {
            const auto description = document(entry.description);
            const auto *root = description.rootObject();
            const auto *list = root ? root->find("RegionData") : nullptr;
            if (!list)
                return {};
            if (list->items.size() != entry.regions.size())
                throw std::runtime_error("worlds.bin: в мире " + entry.name + " число RegionData не равно числу регионов");

            std::vector<Region> out;
            out.reserve(list->items.size());
            for (std::size_t i = 0; i < list->items.size(); ++i)
                if (const auto *data = description.resolve(list->items[i]))
                    out.emplace_back(*data, document(entry.regions[i]), entry.name);
            return out;
        }

        // Паспорта слоёв мира — по одному на документ из entry.layers, в том же порядке.
        // Лежат сразу за описанием мира: для каждого региона u32 число слоёв и столько же паспортов (Layer).
        [[nodiscard]] std::vector<Layer> layers(const WorldEntry &entry) const
        {
            const auto bytes = file_.bytes();
            const std::size_t from = std::size_t{entry.description.offset} + entry.description.size;
            if (from > bytes.size())
                throw std::runtime_error("worlds.bin: паспорта слоёв выходят за конец файла");
            FileReader r{bytes.subspan(from)};

            std::vector<Layer> out;
            out.reserve(entry.layers.size());
            for (std::size_t region = 0; region < entry.regions.size(); ++region)
                for (auto count = r.read_le<std::uint32_t>(); count > 0; --count)
                    out.emplace_back(r, region);
            if (out.size() != entry.layers.size())
                throw std::runtime_error("worlds.bin: в мире " + entry.name + " число паспортов слоёв не равно числу слоёв");
            return out;
        }

    private:
        static constexpr std::uint16_t kVersion = 3;

        MappedFile file_;
        std::uint16_t version_ = 0;
        std::vector<WorldEntry> entries_;
    };
} // namespace world
