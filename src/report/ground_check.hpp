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
#include "ground_query.hpp"
#include "media.hpp"
#include "model_bounds.hpp"
#include "model_skeleton.hpp"
#include "room_ground.hpp"
#include "worlds.hpp"

namespace report
{
    // Проверка земли под комнатами: для каждой комнаты, у которой есть плитки ландшафта, собираются
    // куски земли — тот же путь, что во вьювере и экспорте. Возвращает число сбоев.
    // only — только комнаты, в имени пакета которых есть этот текст ("world_z1_twn"); пусто — все.
    inline std::size_t checkGround(const DataPaths &paths, std::string_view only = {})
    {
        using assets::Select;
        using Clock = std::chrono::steady_clock;

        const auto start = Clock::now();
        const catalog::Catalog cat{paths.scripts(), paths.manifest()};
        upak::Media media{paths.gameData, cat.manifest()};
        assets::AssetQuery query{cat, media};
        assets::GroundQuery groundQuery{cat, media};
        const world::Worlds worlds{paths.worlds()};
        const world::RoomGround rooms{worlds};

        std::size_t checked = 0, withGround = 0, patches = 0, vertices = 0, triangles = 0, failed = 0;
        std::set<std::string> materials;
        std::map<std::string, std::size_t> missing;
        std::vector<std::string> examples;
        for (const auto &entry : cat.entries())
        {
            if (entry.kind != catalog::Entry::Kind::Room || entry.name.find(only) == std::string::npos)
                continue;
            const auto *where = rooms.of(entry.name);
            if (!where || where->tiles.empty())
                continue; // подземелье или плитка ландшафта: земли нет
            ++checked;
            media.releasePackages();
            try
            {
                const auto model = query.select(entry, Select::Descriptions | Select::Meshes);
                const auto bounds = assets::modelBounds(model, assets::ModelSkeleton{model});
                const auto ground = groundQuery.select(where->world, where->tiles, bounds);
                withGround += !ground.patches.empty();
                patches += ground.patches.size();
                for (const auto &patch : ground.patches)
                {
                    vertices += patch.mesh.vertexCount();
                    triangles += patch.mesh.indices.size() / 3;
                }
                for (const auto &material : ground.materials)
                    materials.insert(material.description.name);
                for (const auto &text : ground.missing)
                    if (missing[text]++ == 0 && examples.size() < 10)
                        examples.push_back(entry.name + ": не найдено: " + text);
            }
            catch (const std::exception &ex)
            {
                ++failed;
                if (examples.size() < 10)
                    examples.push_back(entry.name + ": " + ex.what());
            }
        }

        std::println("Проверка земли: комнат с плитками {}, из них с землёй {}, {:.0f} с", checked, withGround,
                     std::chrono::duration<double>(Clock::now() - start).count());
        std::println("  кусков {} (вершин {}, треугольников {}); разных материалов {}", patches, vertices, triangles,
                     materials.size());
        std::println("  не найдено (разных): {}", missing.size());
        std::println("  сбоев: {}", failed);
        for (const auto &example : examples)
            std::println("    ! {}", example);
        return failed;
    }
} // namespace report
