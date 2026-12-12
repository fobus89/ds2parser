#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "blend_map.hpp"
#include "blended_patch_mesh.hpp"
#include "catalog.hpp"
#include "media.hpp"
#include "model_bounds.hpp"
#include "patch_mesh.hpp"
#include "terrain_material.hpp"
#include "terrain_node.hpp"
#include "tile.hpp"

namespace assets
{
    // материал земли и его текстура цвета (если нашлась)
    struct GroundMaterial
    {
        terrain::TerrainMaterial description;
        std::optional<upak::FoundResource> diffuse;
    };

    // один кусок земли: геометрия и материалы его слоёв
    struct GroundPatch
    {
        std::string label;                    // "земля ffffffffx00000000 #37"
        terrain::PatchMesh mesh;
        std::array<std::size_t, 4> materials; // слой куска (PatchMesh::Range::layer) → номер в Ground::materials
        std::size_t layerCount = 0;           // сколько материалов у куска (1..4)
        terrain::BlendedPatchMesh blended;    // тот же кусок одной сеткой с весами материалов
    };

    // Земля под комнатами: куски плиток и их материалы. Текстуры живут в пакетах,
    // пока upak::Media не освободит их (releasePackages).
    struct Ground
    {
        std::vector<GroundMaterial> materials;
        std::vector<GroundPatch> patches;
        std::vector<std::string> missing; // чего не нашлось: плитки, материала, текстуры
    };

    // Собирает землю: читает плитки мира (пакеты "<мир>_terrain<X>x<Y>" в maps.upak), берёт из них куски,
    // задевающие нужный прямоугольник, и находит их материалы (scripts.obsp) и текстуры (media.upak).
    //
    //   assets::GroundQuery query{cat, media};
    //   const auto ground = query.select("world", tiles, bounds);   // tiles — world::RoomGround, bounds — modelBounds
    class GroundQuery
    {
    public:
        GroundQuery(const catalog::Catalog &cat, upak::Media &media) : cat_{cat}, media_{media} {}

        // Куски плиток tiles, которые по X и Y задевают коробку bounds, расширенную на один кусок.
        // Высота не сравнивается: земля обычно лежит под комнатой.
        [[nodiscard]] Ground select(std::string_view world, std::span<const std::array<std::int32_t, 2>> tiles,
                                    const Bounds &bounds)
        {
            Ground out;
            if (bounds.empty())
                return out;
            std::unordered_map<std::string, std::size_t> known; // имя материала → номер в out.materials
            for (const auto &[x, y] : tiles)
            {
                const terrain::Tile tile{x, y};
                try
                {
                    addTile(out, known, world, tile, bounds);
                }
                catch (const std::exception &ex)
                {
                    out.missing.push_back("плитка земли " + tile.token() + ": " + ex.what());
                }
            }
            return out;
        }

    private:
        static constexpr float kMargin = terrain::TerrainNode::kPatchSize;

        void addTile(Ground &out, std::unordered_map<std::string, std::size_t> &known, std::string_view world,
                     terrain::Tile tile, const Bounds &bounds)
        {
            // Регион может назвать плитку, которой в игре нет вовсе (8 таких на всю игру): там просто нет земли.
            const auto *package = cat_.manifest().findPackage(tile.package(world));
            if (!package || !package->inArchive())
                return;
            const auto nodeBytes = media_.find(*package, tile.token(), upak::ResourceKind::Raw);
            if (!nodeBytes)
            {
                out.missing.push_back("плитка земли " + tile.token());
                return;
            }
            const terrain::TerrainNode node{nodeBytes->data()};
            const auto blendBytes = media_.find(*package, tile.token() + "_cbla_16bit", upak::ResourceKind::Dds);
            std::optional<terrain::BlendMap> blend;
            if (blendBytes)
                blend.emplace(blendBytes->data());
            else
                out.missing.push_back("карта смешивания плитки " + tile.token());

            for (std::size_t patch = 0; patch < terrain::TerrainNode::kPatches; ++patch)
            {
                const float x = tile.patchX(patch), y = tile.patchY(patch);
                const bool outside = x > bounds.hi.x + kMargin || x + terrain::TerrainNode::kPatchSize < bounds.lo.x - kMargin ||
                                     y > bounds.hi.y + kMargin || y + terrain::TerrainNode::kPatchSize < bounds.lo.y - kMargin;
                if (node.layers[patch].empty() || outside)
                    continue;

                GroundPatch item{std::format("земля {} #{}", tile.token(), patch), {}, {}, 0, {}};
                std::array<float, 4> scales{};
                for (std::size_t layer = 0; layer < node.layers[patch].size() && layer < 4; ++layer)
                {
                    item.materials[layer] = material(out, known, node.materials[node.layers[patch][layer]]);
                    scales[layer] = out.materials[item.materials[layer]].description.scale;
                    item.layerCount = layer + 1;
                }
                item.mesh = terrain::PatchMesh{node, blend ? &*blend : nullptr, tile, patch, scales};
                item.blended = terrain::BlendedPatchMesh{node, blend ? &*blend : nullptr, tile, patch};
                if (!item.mesh.indices.empty())
                    out.patches.push_back(std::move(item));
            }
        }

        // номер материала в out.materials; каждый материал ищется один раз
        std::size_t material(Ground &out, std::unordered_map<std::string, std::size_t> &known, const std::string &name)
        {
            const auto [slot, isNew] = known.try_emplace(name, out.materials.size());
            if (!isNew)
                return slot->second;

            auto description = terrain::findTerrainMaterial(cat_.scripts(), name);
            if (!description)
            {
                out.missing.push_back("материал земли " + name);
                description.emplace(name, obsp::bod::Document{});
            }
            GroundMaterial result{std::move(*description), std::nullopt};
            const auto *package = cat_.manifest().findPackage(lower(result.description.package));
            if (package && !result.description.diffuse.empty())
                result.diffuse = media_.find(*package, result.description.diffuse, upak::ResourceKind::Dds);
            if (!result.diffuse)
                out.missing.push_back("текстура земли " + result.description.diffuse + " (материал " + name + ")");
            out.materials.push_back(std::move(result));
            return slot->second;
        }

        static std::string lower(std::string_view text)
        {
            std::string out(text);
            for (auto &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        const catalog::Catalog &cat_;
        upak::Media &media_;
    };
} // namespace assets
