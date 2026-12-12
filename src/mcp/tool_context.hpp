#pragma once

#include <charconv>
#include <cstddef>
#include <exception>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

#include "asset_query.hpp"
#include "catalog.hpp"
#include "data_paths.hpp"
#include "media.hpp"
#include "room_ground.hpp"
#include "room_links.hpp"
#include "room_objects.hpp"
#include "worlds.hpp"

namespace mcp
{
    // Всё, с чем работают инструменты сервера: каталог, архивы, запросы и соседи комнат.
    // Живёт, пока работает сервер; распакованные пакеты освобождаются после каждого вызова (см. Server).
    struct ToolContext
    {
        DataPaths paths;
        catalog::Catalog cat;
        upak::Media media;
        assets::AssetQuery query;
        std::optional<world::Worlds> worlds;        // пусто — worlds.bin не прочитан
        std::optional<world::RoomLinks> links;      // соседи комнат
        std::optional<world::RoomObjects> objects;  // что расставлено в комнатах
        std::optional<world::RoomGround> ground;    // какие плитки земли лежат под комнатами

        explicit ToolContext(const DataPaths &dataPaths)
            : paths{dataPaths}, cat{paths.scripts(), paths.manifest(), paths.worlds()},
              media{paths.gameData, cat.manifest()},
              query{cat, media}
        {
            try
            {
                worlds.emplace(paths.worlds());
                links.emplace(*worlds);
                objects.emplace(*worlds);
                ground.emplace(*worlds);
            }
            catch (const std::exception &)
            {
            }
        }

        // запись каталога по имени (регистр не важен; при нескольких совпадениях — первая точная)
        [[nodiscard]] const catalog::Entry &entry(std::string_view name) const
        {
            const auto found = cat.search(name);
            if (found.empty())
                throw std::runtime_error("в каталоге нет записи «" + std::string(name) + "» — найди имя инструментом search");
            return *found.front();
        }

        // Ресурс по идентификатору "пакет#номер" (их выдаёт инструмент resources): "armor#12".
        struct Resource
        {
            const manifest::PackageEntry *package = nullptr;
            const upak::ResourceEntry *entry = nullptr;
            std::span<const unsigned char> data;
        };

        [[nodiscard]] Resource resource(std::string_view id)
        {
            const auto mark = id.rfind('#');
            std::size_t index = 0;
            if (mark == std::string_view::npos ||
                std::from_chars(id.data() + mark + 1, id.data() + id.size(), index).ptr != id.data() + id.size())
                throw std::runtime_error("идентификатор ресурса должен быть вида «пакет#номер», а пришло «" + std::string(id) + "»");
            const auto *package = cat.manifest().findPackage(id.substr(0, mark));
            if (!package || !media.holds(*package))
                throw std::runtime_error("нет пакета «" + std::string(id.substr(0, mark)) + "»");
            const auto &opened = media.package(*package);
            if (index >= opened.resources().size())
                throw std::runtime_error("в пакете " + package->name + " нет ресурса №" + std::to_string(index));
            const auto &entry = opened.resources()[index];
            return {package, &entry, opened.data(entry)};
        }

        // идентификатор ресурса для ответа
        [[nodiscard]] static std::string id(const upak::FoundResource &resource)
        {
            return resource.package->name + "#" + std::to_string(resource.entry->index);
        }
    };
} // namespace mcp
