#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "file_reader.hpp"
#include "span.hpp"

namespace world
{
    // Одна строка таблицы миров в начале worlds.bin: где лежат документы мира.
    //
    // Пример — первая строка, мир dlc1_world:
    //   u32  длина имени          10
    //   имя                       "dlc1_world"
    //   u64  хеш имени            0x872e522c29328cb7
    //   Span описание мира        [35528, 3722]    BOD класса World: список регионов (RegionData)
    //   u32  число регионов       40
    //   Span × 40                 BOD класса WorldRegion — по одному на регион, в порядке RegionData
    //   u32  число слоёв          211
    //   Span × 211                BOD класса RegionLayer — расставленные объекты
    //   u8   test                 0 — мир игры; 1 — тестовый (combat_test, playground...)
    struct WorldEntry
    {
        std::string name;
        std::uint64_t hash = 0;
        Span description;
        std::vector<Span> regions;
        std::vector<Span> layers;
        bool test = false;

        explicit WorldEntry(FileReader &r)
        {
            name = r.next_string(r.read_le<std::uint32_t>());
            hash = r.read_le<std::uint64_t>();
            description = Span{r};
            for (auto *list : {&regions, &layers})
            {
                const auto count = r.read_le<std::uint32_t>();
                list->reserve(count);
                for (std::uint32_t i = 0; i < count; ++i)
                    list->emplace_back(r);
            }
            test = r.read_le<std::uint8_t>() != 0;
        }
    };
} // namespace world
