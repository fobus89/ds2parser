#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "area.hpp"
#include "region.hpp"
#include "territory.hpp"
#include "worlds.hpp"

namespace world
{
    // Имя локации по имени региона — для комнат, которых нет ни в одной территории игры.
    // Регионы одного места названы с общим началом:
    //   "Z2_OS_02", "Z2_OS_07"       → "Z2_OS"    (зона и место: первые два слова, если имя начинается с Z<цифра>)
    //   "Crypt_Rm01", "Crypt_Door"   → "Crypt"    (у дополнений зоны в имени нет: первое слово)
    [[nodiscard]] inline std::string areaName(std::string_view region)
    {
        auto cut = region.find('_');
        const bool hasZone = region.size() > 1 && (region[0] == 'Z' || region[0] == 'z') &&
                             std::isdigit(static_cast<unsigned char>(region[1]));
        if (hasZone && cut != std::string_view::npos)
            cut = region.find('_', cut + 1);
        return std::string(region.substr(0, cut));
    }

    // Локации всех миров игры (тестовые миры пропускаются).
    // hasRoom(имя пакета) — есть ли такая комната в архиве. У региона без пакета геометрии нет, но в нём
    // бывает расставленное: манекены Трёх Камней записаны в Z1_Twn_Rm01, двери между комнатами города —
    // в Z1_Twn_Door. Такие регионы идут в Area::objectRooms.
    //
    // Сначала идут территории игры (см. Territory) — у них настоящие названия: TriStone, StonefathersVale.
    // Территория из нескольких миров (DeathTomb есть в четырёх зонах) даёт по локации на мир,
    // с миром в скобках. Территория, чьи комнаты целиком повторяют уже добавленную, пропускается
    // (MakerTownName — тот же TriStone). Комнаты, которых нет ни в одной территории, собираются
    // в локации по началу имени региона (areaName), как раньше.
    //
    // У некоторых комнат есть второй вариант с буквой D на конце (Z1_Twn_R02 и Z1_Twn_R02D) — та же
    // комната в другом состоянии сюжета, стоит на том же месте. В локацию берётся вариант без D,
    // иначе две комнаты наложились бы друг на друга.
    //
    // Регион без комнаты идёт в ту территорию, где он записан (Z1_Twn_Rm01 — в TriStone). Если его нет
    // ни в одной территории (Z1_Twn_Door), он идёт в локацию своего мира, где больше всего комнат
    // с тем же началом имени (Z1_Twn → TriStone).
    [[nodiscard]] inline std::vector<Area> areas(const Worlds &worlds, std::span<const Territory> territories,
                                                 const std::function<bool(std::string_view)> &hasRoom)
    {
        std::vector<Area> out;
        std::vector<std::string> placed; // комнаты, уже попавшие в локацию с названием
        for (const auto &entry : worlds.entries())
        {
            if (entry.test)
                continue;
            const auto regions = worlds.regions(entry);
            const auto worldFirst = out.size(); // с этого места идут локации этого мира
            const auto usable = [&](const Region &region) {
                if (!hasRoom(region.room))
                    return false;
                const bool isVariant = !region.name.empty() && (region.name.back() == 'D' || region.name.back() == 'd') &&
                                       std::ranges::any_of(regions, [&](const Region &other) {
                                           return other.name.size() + 1 == region.name.size() &&
                                                  region.name.starts_with(other.name) && hasRoom(other.room);
                                       });
                return !isVariant;
            };

            // 1. территории игры, у которых есть комнаты в этом мире
            for (const auto &territory : territories)
            {
                Area area{territory.name, territory.code, entry.name, {}, {}};
                bool severalWorlds = false;
                for (const auto &[world, regionName] : territory.regions)
                {
                    severalWorlds = severalWorlds || world != entry.name;
                    const auto region = std::ranges::find(regions, regionName, &Region::name);
                    if (world != entry.name || region == regions.end())
                        continue;
                    if (usable(*region) && !std::ranges::contains(area.rooms, region->room))
                        area.rooms.push_back(region->room);
                    else if (!hasRoom(region->room) && !std::ranges::contains(area.objectRooms, region->room))
                        area.objectRooms.push_back(region->room);
                }
                const bool repeats = std::ranges::any_of(out, [&](const Area &other) { return other.rooms == area.rooms; });
                if (area.rooms.empty() || repeats)
                    continue;
                if (severalWorlds)
                    area.name += " (" + entry.name + ")";
                placed.insert(placed.end(), area.rooms.begin(), area.rooms.end());
                placed.insert(placed.end(), area.objectRooms.begin(), area.objectRooms.end());
                out.push_back(std::move(area));
            }

            // 2. остальные комнаты мира — по началу имени региона
            const auto first = out.size();
            for (const auto &region : regions)
            {
                if (!usable(region) || std::ranges::contains(placed, region.room))
                    continue;
                const auto name = areaName(region.name);
                auto area = std::find_if(out.begin() + static_cast<std::ptrdiff_t>(first), out.end(),
                                         [&](const Area &a) { return a.name == name; });
                if (area == out.end())
                    area = out.insert(out.end(), Area{name, name, entry.name, {}, {}});
                area->rooms.push_back(region.room);
            }

            // 3. регионы без комнаты, которых нет ни в одной территории
            std::unordered_map<std::string_view, std::string> placeOf; // комната → начало имени её региона
            for (const auto &region : regions)
                placeOf.emplace(region.room, areaName(region.name));
            for (const auto &region : regions)
            {
                if (hasRoom(region.room) || std::ranges::contains(placed, region.room))
                    continue;
                const auto &place = placeOf.at(region.room);
                Area *best = nullptr;
                std::ptrdiff_t bestRooms = 0;
                for (auto area = out.begin() + static_cast<std::ptrdiff_t>(worldFirst); area != out.end(); ++area)
                {
                    const auto same = std::ranges::count_if(area->rooms, [&](const std::string &room) { return placeOf.at(room) == place; });
                    if (same > bestRooms)
                    {
                        best = &*area;
                        bestRooms = same;
                    }
                }
                if (best)
                    best->objectRooms.push_back(region.room);
            }
        }
        return out;
    }
} // namespace world
