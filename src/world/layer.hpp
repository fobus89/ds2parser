#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "bod_document.hpp"
#include "bod_header.hpp"
#include "file_reader.hpp"

namespace world
{
    // Паспорт одного слоя региона: как слой называется и какие пакеты media.upak ему нужны.
    // Паспорта лежат в worlds.bin между описанием мира и первым регионом, слой за слоем,
    // в том же порядке, что и документы слоёв (WorldEntry::layers).
    //
    // Пример — слой Geo региона Z1_LD_Rm15:
    //   f32 × 4  нижний угол коробки объектов   6693, -58695, 12866, 0
    //   f32 × 4  верхний угол                   11550, -55359, 15017, 0     (слой пуст — FLT_MAX и -FLT_MAX)
    //   BOD      <RegionLayerData> ID = 0, Name = "Geo", Bakeable = 1,
    //            PackageIDs = [10504 z1_modularset, 10762 zone01_ld_rm11, 10392 zone01_modulardungeon_props]
    //
    // По PackageIDs выбирается класс объекта, когда тёзок несколько: ящик z1_prop_crate_a_br есть
    // в zone01_town_props и в zone01_modulardungeon_props, дверь double_door — в четырёх пакетах.
    struct Layer
    {
        std::size_t region = 0;                  // номер региона в мире (порядок World.RegionData)
        std::uint32_t id = 0;                    // номер слоя внутри региона
        std::string name;                        // "Geo", "Scripts", "Lights", "Combat"...
        bool bakeable = false;                   // слой с неподвижной геометрией и светом
        std::vector<std::uint16_t> packageIds;   // пакеты, из которых слой берёт классы и предметы
        std::array<float, 4> boxMin{}, boxMax{}; // коробка объектов слоя в мире (четвёртое число — 0)

        Layer(FileReader &r, std::size_t regionIndex) : region{regionIndex}
        {
            for (auto *corner : {&boxMin, &boxMax})
                for (auto &value : *corner)
                    value = r.read_le<float>();

            const obsp::BodHeader header{r};
            const auto doc = obsp::bod::Document::parseInline(r, {});
            const auto *data = doc.rootObject();
            if (!data)
                return;
            if (const auto *v = data->find("ID"))
                id = v->integer;
            if (const auto *v = data->find("Name"); v && v->isText())
                name = v->text;
            if (const auto *v = data->find("Bakeable"))
                bakeable = v->integer != 0;
            if (const auto *v = data->find("PackageIDs"))
                for (const auto &item : v->items)
                    packageIds.push_back(static_cast<std::uint16_t>(item.integer));
        }
    };
} // namespace world
