#pragma once

#include <chrono>
#include <cstddef>
#include <exception>
#include <map>
#include <print>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "asset_query.hpp"
#include "catalog.hpp"
#include "data_paths.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "model_skeleton.hpp"
#include "part_placement.hpp"
#include "placed_query.hpp"
#include "room_objects.hpp"
#include "worlds.hpp"

namespace report
{
    // Проверка расставленного в комнатах (worlds.bin): у каждого предмета ищутся ресурсы,
    // разбираются меши, части ставятся по скелету — тот же путь, что во вьювере.
    // Одинаковые предметы проверяются один раз. Возвращает число сбоев.
    // only — только комнаты, в имени пакета которых есть этот текст ("world_z1_twn"); пусто — все.
    inline std::size_t checkPlaced(const DataPaths &paths, std::string_view only = {})
    {
        using assets::AssetKind;
        using assets::Select;
        using Clock = std::chrono::steady_clock;

        const auto start = Clock::now();
        const catalog::Catalog cat{paths.scripts(), paths.manifest()};
        upak::Media media{paths.gameData, cat.manifest()};
        assets::AssetQuery query{cat, media};
        assets::PlacedQuery placed{cat, query};
        const world::Worlds worlds{paths.worlds()};
        world::RoomObjects objects{worlds};

        std::size_t rooms = 0, total = 0, shown = 0, staticObjects = 0, withoutMesh = 0, lostParts = 0, failed = 0;
        std::size_t parts = 0, biggestParts = 0; // частей у разных предметов всего и у самого большого
        std::string biggest;
        std::set<std::string> seen;
        std::map<std::string, std::size_t> missing;
        std::vector<std::string> examples;
        const auto note = [&](std::string text) {
            if (examples.size() < 10)
                examples.push_back(std::move(text));
        };

        for (const auto &entry : worlds.entries())
            for (const auto &region : worlds.regions(entry))
            {
                if (region.room.find(only) == std::string::npos) // регионы без своей комнаты тоже: в них бывают предметы
                    continue;
                const auto list = objects.of(region.room);
                rooms += !list.empty();
                total += list.size();
                for (const auto &placement : list)
                {
                    const auto key = placed.key(placement);
                    if (key.empty())
                        continue; // свет, триггер, звук — показывать нечего
                    ++shown;
                    staticObjects += placement.className == "StaticObject";
                    if (!seen.insert(key).second)
                        continue;
                    media.releasePackages(); // память не растёт: распакованное живёт один предмет
                    try
                    {
                        const auto model = placed.select(placement, Select::Descriptions | Select::Meshes);
                        for (const auto &text : model.missing)
                        {
                            if (missing[text.substr(0, text.find(' '))]++ < 3)
                                note(region.room + " / " + placement.name + ": не найдено: " + text);
                        }
                        withoutMesh += model.count(AssetKind::Mesh) == 0;
                        const assets::ModelSkeleton skeleton{model};
                        std::size_t own = 0;
                        for (std::size_t i = 0; i < model.assets.size(); ++i)
                        {
                            if (model.assets[i].kind != AssetKind::Mesh)
                                continue;
                            const mesh::Mesh parsed{model.assets[i].resource.data()};
                            for (const auto &visual : assets::meshVisuals(model, i))
                            {
                                if (visual.meshId >= parsed.parts.size())
                                    continue;
                                ++own;
                                lostParts += !assets::PartPlacement{parsed.parts[visual.meshId], skeleton,
                                                                     visual.description, visual.refNode}
                                                  .problem()
                                                  .empty();
                            }
                        }
                        parts += own;
                        if (own > biggestParts)
                        {
                            biggestParts = own;
                            biggest = key;
                        }
                    }
                    catch (const std::exception &ex)
                    {
                        ++failed;
                        note(region.room + " / " + placement.name + ": " + ex.what());
                    }
                }
            }

        std::string lost;
        for (const auto &[kind, count] : missing)
            lost += (lost.empty() ? "" : ", ") + kind + " " + std::to_string(count);
        std::println("Проверка расставленного: комнат {}, объектов {}, {:.0f} с", rooms, total,
                     std::chrono::duration<double>(Clock::now() - start).count());
        std::println("  с моделью: {} (StaticObject {}, классы игры {}); без модели (свет, триггеры, звук): {}", shown,
                     staticObjects, shown - staticObjects, total - shown);
        std::println("  разных предметов: {}; из них без меша {}; частей {} (без узла {}); больше всего частей — {}: {}",
                     seen.size(), withoutMesh, parts, lostParts, biggest.empty() ? "нет" : biggest, biggestParts);
        std::println("  не найдено: {}", lost.empty() ? "нет" : lost);
        std::println("  сбоев: {}", failed);
        for (const auto &example : examples)
            std::println("    ! {}", example);
        return failed;
    }
} // namespace report
