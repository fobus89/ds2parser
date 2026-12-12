#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

#include "blend_map.hpp"
#include "math3d.hpp"
#include "terrain_node.hpp"
#include "tile.hpp"

namespace terrain
{
    // Геометрия одного куска земли в координатах мира, готовая для видеокарты и для .glb.
    //
    // Клетка куска целиком отдаётся одному материалу — тому, у кого в ней больше вес по карте смешивания
    // (BlendMap::mainLayer). Плавных переходов между материалами нет: граница идёт по клеткам (62.5 единицы).
    // Зато кусок рисуется обычными материалами с одной текстурой и без переделок уходит в .glb.
    struct PatchMesh
    {
        // треугольники одного материала куска
        struct Range
        {
            std::size_t layer = 0; // номер в TerrainNode::layers[patch] (0..3)
            std::uint32_t indexStart = 0;
            std::uint32_t indexCount = 0;
        };

        static constexpr std::size_t kVertexFloats = 12; // позиция 3, нормаль 3, касательная 4, UV 2 — как у статичной части меша

        std::vector<float> vertices;
        std::vector<std::uint16_t> indices; // обход по часовой стрелке, если смотреть сверху, — как у мешей игры
        std::vector<Range> ranges;
        math3d::Vec3 boundsMin{}, boundsMax{};

        [[nodiscard]] std::size_t vertexCount() const noexcept { return vertices.size() / kVertexFloats; }

        PatchMesh() = default;

        // blend — карта смешивания плитки; nullptr — весь кусок рисуется первым материалом.
        // scales — размер повтора текстуры у каждого материала куска (TerrainMaterial::scale).
        PatchMesh(const TerrainNode &node, const BlendMap *blend, Tile tile, std::size_t patch, std::span<const float> scales)
        {
            constexpr auto kCells = TerrainNode::kCellsPerSide;
            constexpr auto kPoints = TerrainNode::kPointsPerSide;
            const float originX = tile.patchX(patch), originY = tile.patchY(patch);

            // какой материал у каждой клетки; kNone — дыра
            constexpr std::uint8_t kNone = 255;
            std::array<std::uint8_t, kCells * kCells> cellLayer{};
            const auto layerCount = node.layers[patch].size();
            const bool walled = hasFillerWall(node, patch);
            for (std::size_t row = 0; row < kCells; ++row)
                for (std::size_t column = 0; column < kCells; ++column)
                {
                    const auto layer = blend ? blend->mainLayer(patch, column, row) : 0;
                    cellLayer[row * kCells + column] = node.hole(patch, column, row) || isWall(node, patch, column, row, walled)
                                                           ? kNone
                                                           : static_cast<std::uint8_t>(layer < layerCount ? layer : 0);
                }

            bool first = true;
            for (std::size_t layer = 0; layer < layerCount; ++layer)
            {
                const float scale = layer < scales.size() && scales[layer] > 0 ? scales[layer] : 100.0f;
                std::array<std::uint16_t, kPoints * kPoints> remap; // точка сетки → номер вершины этого материала
                remap.fill(kUnused);
                const auto vertex = [&](std::size_t column, std::size_t row) {
                    auto &slot = remap[row * kPoints + column];
                    if (slot != kUnused)
                        return slot;
                    slot = static_cast<std::uint16_t>(vertexCount());
                    const math3d::Vec3 p{originX + static_cast<float>(column) * TerrainNode::kCellSize,
                                         originY + static_cast<float>(row) * TerrainNode::kCellSize,
                                         node.height(patch, column, row)};
                    // уклон по соседним точкам куска; на краю куска — по одной стороне
                    const auto c0 = column > 0 ? column - 1 : column, c1 = column + 1 < kPoints ? column + 1 : column;
                    const auto r0 = row > 0 ? row - 1 : row, r1 = row + 1 < kPoints ? row + 1 : row;
                    const float dx = (node.height(patch, c1, row) - node.height(patch, c0, row)) /
                                     (static_cast<float>(c1 - c0) * TerrainNode::kCellSize);
                    const float dy = (node.height(patch, column, r1) - node.height(patch, column, r0)) /
                                     (static_cast<float>(r1 - r0) * TerrainNode::kCellSize);
                    const auto normal = math3d::normalize({-dx, -dy, 1});
                    const auto tangent = math3d::normalize({1, 0, dx});
                    vertices.insert(vertices.end(), {p.x, p.y, p.z, normal.x, normal.y, normal.z, tangent.x, tangent.y,
                                                     tangent.z, 1.0f, p.x / scale, p.y / scale});
                    if (first)
                        boundsMin = boundsMax = p;
                    first = false;
                    boundsMin = {(std::min)(boundsMin.x, p.x), (std::min)(boundsMin.y, p.y), (std::min)(boundsMin.z, p.z)};
                    boundsMax = {(std::max)(boundsMax.x, p.x), (std::max)(boundsMax.y, p.y), (std::max)(boundsMax.z, p.z)};
                    return slot;
                };

                const auto start = static_cast<std::uint32_t>(indices.size());
                for (std::size_t row = 0; row < kCells; ++row)
                    for (std::size_t column = 0; column < kCells; ++column)
                    {
                        if (cellLayer[row * kCells + column] != layer)
                            continue;
                        const auto a = vertex(column, row), b = vertex(column + 1, row), c = vertex(column, row + 1),
                                   d = vertex(column + 1, row + 1);
                        // диагональ клеток чередуется, чтобы склон не шёл «в полоску»
                        if ((column + row) % 2 == 0)
                            indices.insert(indices.end(), {a, c, d, a, d, b});
                        else
                            indices.insert(indices.end(), {a, c, b, b, c, d});
                    }
                if (const auto count = static_cast<std::uint32_t>(indices.size()) - start; count != 0)
                    ranges.push_back({layer, start, count});
            }
        }

        // Клетка-«штора»: отвесная стена, которой в игре не видно, а у нас она висит под краем земли.
        // Точки, где земли нет, в файле записаны с высотой около нуля (0, 1.4, 8.6…), и земля к ним
        // спускается лесенкой клеток: плитка (1,0) кусок 198 клетка (1,1) — углы 3007.8, 4886.8, 0, 0;
        // в Балевуде и Выжженном перевале такие стены висят до 128 м. Клетка — стена, если:
        //   перепад углов больше kWallDrop (25 м на 62.5 единицы) — у обычных склонов земли первой зоны
        //   перепад не больше 23 м (build/claude_test/steepcount_dev), у штор — 70…128 м;
        //   или угол на заполнителе (ниже kFillerHeight) и перепад больше kFillerDrop.
        // В куске, где нашлась хоть одна такая клетка, стеной считается и всякая клетка круче kFillerDrop:
        // это верх той же лесенки (128 → 109 м над срезанным низом). Стены не рисуются, как дыры.
        [[nodiscard]] static bool isFillerWall(const TerrainNode &node, std::size_t patch, std::size_t column, std::size_t row) noexcept
        {
            const float drop = cellDrop(node, patch, column, row);
            return drop > kWallDrop || (cellLow(node, patch, column, row) < kFillerHeight && drop > kFillerDrop);
        }

        // клетка не рисуется как стена; walled — hasFillerWall(node, patch)
        [[nodiscard]] static bool isWall(const TerrainNode &node, std::size_t patch, std::size_t column, std::size_t row,
                                         bool walled) noexcept
        {
            return walled && (isFillerWall(node, patch, column, row) || cellDrop(node, patch, column, row) > kFillerDrop);
        }

        [[nodiscard]] static bool hasFillerWall(const TerrainNode &node, std::size_t patch) noexcept
        {
            for (std::size_t row = 0; row < TerrainNode::kCellsPerSide; ++row)
                for (std::size_t column = 0; column < TerrainNode::kCellsPerSide; ++column)
                    if (!node.hole(patch, column, row) && isFillerWall(node, patch, column, row))
                        return true;
            return false;
        }

    private:
        static constexpr std::uint16_t kUnused = 0xFFFF;

        // разница между самым высоким и самым низким углом клетки
        [[nodiscard]] static float cellDrop(const TerrainNode &node, std::size_t patch, std::size_t column, std::size_t row) noexcept
        {
            const auto [low, high] = cornerRange(node, patch, column, row);
            return high - low;
        }

        // самый низкий угол клетки по модулю высоты (заполнитель — около нуля)
        [[nodiscard]] static float cellLow(const TerrainNode &node, std::size_t patch, std::size_t column, std::size_t row) noexcept
        {
            return (std::min)({std::fabs(node.height(patch, column, row)), std::fabs(node.height(patch, column + 1, row)),
                               std::fabs(node.height(patch, column, row + 1)), std::fabs(node.height(patch, column + 1, row + 1))});
        }

        [[nodiscard]] static std::pair<float, float> cornerRange(const TerrainNode &node, std::size_t patch, std::size_t column,
                                                                 std::size_t row) noexcept
        {
            const float corners[4] = {node.height(patch, column, row), node.height(patch, column + 1, row),
                                      node.height(patch, column, row + 1), node.height(patch, column + 1, row + 1)};
            const auto [low, high] = std::minmax_element(std::begin(corners), std::end(corners));
            return {*low, *high};
        }
        static constexpr float kFillerHeight = 500.0f; // 5 м: ниже — заполнитель точки без земли
        static constexpr float kFillerDrop = 1000.0f;  // 10 м в клетке у заполнителя — стена
        static constexpr float kWallDrop = 2500.0f;    // 25 м в клетке — стена в любом месте
    };
} // namespace terrain
