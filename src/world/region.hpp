#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

#include "bod_document.hpp"

namespace world
{
    // Регион мира — одна комната или участок: то, что игра подгружает целиком.
    //
    // Собирается из двух документов worlds.bin:
    //   World.RegionData[i]  <WorldRegionData>  ID = 24, Name = "Z1_MD1_Rm00", PackageIDs = [10560, 10514, ...]
    //   WorldRegion № i      LoadRegions — что грузить рядом (регионы и плитки земли); там же свет, туман, солнце
    // Геометрия региона лежит в maps.upak в пакете "<мир>_<имя региона>" маленькими буквами:
    // мир world + Z1_MD1_Rm00 → world_z1_md1_rm00.
    struct Region
    {
        std::uint32_t id = 0;
        std::string name;
        bool canLoad = true;                  // у служебных регионов (Global) — false
        std::vector<std::uint16_t> packageIds; // пакеты media.upak, нужные региону
        std::string room;                      // имя пакета-комнаты в maps.upak (может не существовать)
        // Какие регионы игра держит загруженными, пока игрок в этом: объединение всех
        // WorldRegion.LoadRegions[..].LoadOnEnter (пары «регион, слой»; берётся регион). Без повторов и без себя.
        std::vector<std::uint32_t> neighbours;
        // Плитки земли, которые игра держит загруженными вместе с регионом: объекты
        // <TerrainNodeLoadVector2> NodeCoordX = -1, NodeCoordY = 0 в документе WorldRegion. Без повторов.
        // У подземелий список пуст; у Z1_Twn_Ent — (-1,-1), (0,0), (-1,0), (0,-1).
        std::vector<std::array<std::int32_t, 2>> tiles;

        // data — строка World.RegionData; regionDoc — документ WorldRegion этого региона
        Region(const obsp::bod::Object &data, const obsp::bod::Document &regionDoc, std::string_view worldName)
        {
            if (const auto *v = data.find("ID"))
                id = v->integer;
            if (const auto *v = data.find("Name"); v && v->isText())
                name = v->text;
            if (const auto *v = data.find("CanLoad"))
                canLoad = v->integer != 0;
            if (const auto *v = data.find("PackageIDs"))
                for (const auto &item : v->items)
                    packageIds.push_back(static_cast<std::uint16_t>(item.integer));

            room = std::string(worldName) + "_" + name;
            for (auto &c : room)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            for (const auto &[objectId, object] : regionDoc.objects)
            {
                if (object->className.name != "TerrainNodeLoadVector2")
                    continue;
                const auto *x = object->find("NodeCoordX"), *y = object->find("NodeCoordY");
                const std::array tile{static_cast<std::int32_t>(x ? x->integer : 0), static_cast<std::int32_t>(y ? y->integer : 0)};
                if (std::ranges::find(tiles, tile) == tiles.end())
                    tiles.push_back(tile);
            }

            const auto *root = regionDoc.rootObject();
            const auto *loads = root ? root->find("LoadRegions") : nullptr;
            if (!loads)
                return;
            for (const auto &item : loads->items)
                if (const auto *load = regionDoc.resolve(item))
                    if (const auto *onEnter = load->find("LoadOnEnter"))
                        for (const auto &pair : onEnter->items)
                            if (!pair.items.empty())
                                if (const auto other = pair.items.front().integer;
                                    other != id && std::ranges::find(neighbours, other) == neighbours.end())
                                    neighbours.push_back(other);
        }
    };
} // namespace world
