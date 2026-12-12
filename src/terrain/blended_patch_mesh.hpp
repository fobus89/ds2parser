#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "blend_map.hpp"
#include "math3d.hpp"
#include "patch_mesh.hpp"
#include "terrain_node.hpp"
#include "tile.hpp"

namespace terrain
{
    // Кусок земли для плавного смешивания материалов: одна сетка на весь кусок, а в каждой вершине —
    // веса четырёх его материалов из карты смешивания (BlendMap::pointWeights).
    // Смешивает их уже шейдер (в Unity — DS2/TerrainBlend); PatchMesh, наоборот, отдаёт клетку одному материалу.
    //
    // Вершина — 16 чисел:
    //   позиция 3        (12000, -4000, 13150) — единицы мира, как у PatchMesh
    //   нормаль 3        по уклону соседних точек
    //   касательная 4    вдоль X, знак 1
    //   UV 2             X и Y мира в метрах (единицы / 100): повтор каждого материала задаёт шейдер
    //   веса 4           (0.73, 0.27, 0, 0) — доли первого..четвёртого материала куска, в сумме 1
    // Дыры и «шторы» (PatchMesh::isWall) не рисуются, как и у PatchMesh.
    struct BlendedPatchMesh
    {
        static constexpr std::size_t kVertexFloats = 16;

        std::vector<float> vertices;
        std::vector<std::uint16_t> indices; // обход по часовой стрелке, если смотреть сверху, — как у PatchMesh

        [[nodiscard]] std::size_t vertexCount() const noexcept { return vertices.size() / kVertexFloats; }

        BlendedPatchMesh() = default;

        // blend — карта смешивания плитки; nullptr — весь кусок первым материалом
        BlendedPatchMesh(const TerrainNode &node, const BlendMap *blend, Tile tile, std::size_t patch)
        {
            constexpr auto kCells = TerrainNode::kCellsPerSide;
            constexpr auto kPoints = TerrainNode::kPointsPerSide;
            const float originX = tile.patchX(patch), originY = tile.patchY(patch);
            const bool walled = PatchMesh::hasFillerWall(node, patch);

            std::array<std::uint16_t, kPoints * kPoints> remap; // точка сетки → номер вершины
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
                const auto w = blend ? blend->pointWeights(patch, column, row) : std::array<float, 4>{1, 0, 0, 0};
                vertices.insert(vertices.end(), {p.x, p.y, p.z, normal.x, normal.y, normal.z, tangent.x, tangent.y, tangent.z,
                                                 1.0f, p.x / kMetre, p.y / kMetre, w[0], w[1], w[2], w[3]});
                return slot;
            };

            for (std::size_t row = 0; row < kCells; ++row)
                for (std::size_t column = 0; column < kCells; ++column)
                {
                    if (node.hole(patch, column, row) || PatchMesh::isWall(node, patch, column, row, walled))
                        continue;
                    const auto a = vertex(column, row), b = vertex(column + 1, row), c = vertex(column, row + 1),
                               d = vertex(column + 1, row + 1);
                    // диагональ клеток чередуется, как у PatchMesh
                    if ((column + row) % 2 == 0)
                        indices.insert(indices.end(), {a, c, d, a, d, b});
                    else
                        indices.insert(indices.end(), {a, c, b, b, c, d});
                }
        }

    private:
        static constexpr std::uint16_t kUnused = 0xFFFF;
        static constexpr float kMetre = 100.0f; // единиц мира в метре
    };
} // namespace terrain
