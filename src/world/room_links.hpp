#pragma once

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "region.hpp"
#include "worlds.hpp"

namespace world
{
    // Соседи комнат: какие ещё комнаты игра держит загруженными, пока игрок в этой.
    //
    //   const world::RoomLinks links{worlds};
    //   for (const auto &room : links.neighbours("world_z1_ld_rm15"))   // world_z1_ld_rm11, world_z1_ld_tn07, ...
    //
    // Ключ и значения — имена пакетов-комнат (Region::room). Берутся из Region::neighbours всех миров;
    // существует ли пакет с таким именем, здесь не проверяется (у служебных регионов вроде Z1_Sky его нет).
    class RoomLinks
    {
    public:
        explicit RoomLinks(const Worlds &worlds)
        {
            for (const auto &entry : worlds.entries())
            {
                const auto regions = worlds.regions(entry);
                std::unordered_map<std::uint32_t, const Region *> byId;
                for (const auto &region : regions)
                    byId.emplace(region.id, &region);
                for (const auto &region : regions)
                {
                    auto &list = links_[region.room];
                    for (const auto id : region.neighbours)
                        if (const auto it = byId.find(id); it != byId.end())
                            list.push_back(it->second->room);
                }
            }
        }

        // пусто — у комнаты нет соседей или такой комнаты нет в worlds.bin
        [[nodiscard]] std::span<const std::string> neighbours(std::string_view room) const
        {
            const auto it = links_.find(std::string(room));
            return it == links_.end() ? std::span<const std::string>{} : std::span<const std::string>{it->second};
        }

    private:
        std::unordered_map<std::string, std::vector<std::string>> links_;
    };
} // namespace world
