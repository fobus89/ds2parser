#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "region.hpp"
#include "worlds.hpp"

namespace world
{
    // Земля комнаты: в каком она мире и какие плитки ландшафта игра держит рядом с ней.
    //
    //   const world::RoomGround ground{worlds};
    //   if (const auto *found = ground.of("world_z1_twn_r02"))      // world, плитки (-1,-1) (0,0) (-1,0) (0,-1)
    //
    // Плитки — свои (Region::tiles) и тех регионов, что загружены вместе с комнатой (Region::neighbours):
    // у комнат города своих плиток нет, они записаны только у входа Z1_Twn_Ent. У подземелий список пуст.
    class RoomGround
    {
    public:
        struct Ground
        {
            std::string world;                              // мир из worlds.bin: имя пакета плитки начинается с него
            std::vector<std::array<std::int32_t, 2>> tiles; // (x, y) плиток, без повторов
        };

        explicit RoomGround(const Worlds &worlds)
        {
            for (const auto &entry : worlds.entries())
            {
                const auto regions = worlds.regions(entry);
                std::unordered_map<std::uint32_t, const Region *> byId;
                for (const auto &region : regions)
                    byId.emplace(region.id, &region);
                for (const auto &region : regions)
                {
                    Ground ground{entry.name, region.tiles};
                    for (const auto id : region.neighbours)
                        if (const auto it = byId.find(id); it != byId.end())
                            for (const auto &tile : it->second->tiles)
                                if (std::ranges::find(ground.tiles, tile) == ground.tiles.end())
                                    ground.tiles.push_back(tile);
                    grounds_.emplace(region.room, std::move(ground));
                }
            }
        }

        // nullptr — такой комнаты нет в worlds.bin
        [[nodiscard]] const Ground *of(std::string_view room) const
        {
            const auto it = grounds_.find(std::string(room));
            return it == grounds_.end() ? nullptr : &it->second;
        }

    private:
        std::unordered_map<std::string, Ground> grounds_;
    };
} // namespace world
