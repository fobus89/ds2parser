#pragma once

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bod_document.hpp"
#include "scripts_obsp.hpp"

namespace world
{
    // Территория — место игры с собственным названием и списком его регионов. Так игра сама
    // подписывает карту и сохранения, поэтому по этим записям мы называем локации.
    //
    // Записи лежат в scripts.obsp: base/regiontilemappings (71 территория) и
    // extended_base/regiontilemappingsex (12, дополнения). Обе — BOD класса RegionTileList:
    //   Regions = [ <RegionTile> ID = 12, Name = "$Environment.Z1_OS3.StonefathersVale",
    //                            RegionAssignments = [ <RegionTileAssign> World = "world", Region = "Z1_OS_03" ],
    //               <RegionTile> ID = 7,  Name = "$Environment.Z1_MakersVillage.TriStone",
    //                            RegionAssignments = [ world/Z1_Twn_Ent, world/Z1_Twn_R02, ... ] ]
    // У части территорий список регионов пуст (TheDeadPlains), а «регион» Z у ForgeLands — не имя региона.
    struct Territory
    {
        std::string name; // "StonefathersVale" — последнее слово Name; если там заглушка RegionName — code
        std::string code; // "Z1_OS3" — среднее слово Name
        std::vector<std::pair<std::string, std::string>> regions; // мир и имя региона, как в worlds.bin

        Territory(const obsp::bod::Document &doc, const obsp::bod::Object &tile)
        {
            if (const auto *v = tile.find("Name"); v && v->isText())
            {
                const std::string_view full = v->text;
                const auto last = full.rfind('.');
                const auto middle = last == std::string_view::npos ? last : full.rfind('.', last - 1);
                if (middle != std::string_view::npos)
                {
                    code = full.substr(middle + 1, last - middle - 1);
                    name = full.substr(last + 1);
                }
                if (name.empty() || name == "RegionName")
                    name = code;
            }
            const auto *assignments = tile.find("RegionAssignments");
            if (!assignments)
                return;
            for (const auto &item : assignments->items)
            {
                const auto *assign = doc.resolve(item);
                const auto *world = assign ? assign->find("World") : nullptr;
                const auto *region = assign ? assign->find("Region") : nullptr;
                if (world && region && world->isText() && region->isText())
                    regions.emplace_back(world->text, region->text);
            }
        }
    };

    // все территории игры в порядке записей; пусто — записей в scripts.obsp нет
    [[nodiscard]] inline std::vector<Territory> territories(const obsp::ScriptsObsp &scripts)
    {
        static constexpr std::array<std::string_view, 2> kRecords{"base/regiontilemappings",
                                                                   "extended_base/regiontilemappingsex"};
        std::vector<Territory> out;
        for (const auto name : kRecords)
        {
            const auto *record = scripts.findRecord(name);
            if (!record)
                continue;
            const auto doc = scripts.bod(*record);
            const auto *root = doc.rootObject();
            const auto *list = root ? root->find("Regions") : nullptr;
            if (!list)
                continue;
            for (const auto &item : list->items)
                if (const auto *tile = doc.resolve(item))
                    out.emplace_back(doc, *tile);
        }
        return out;
    }
} // namespace world
