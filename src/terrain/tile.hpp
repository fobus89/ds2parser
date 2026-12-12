#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "terrain_node.hpp"

namespace terrain
{
    // Место плитки земли в мире: плитка (x, y) лежит от (x × 16000, y × 16000) в сторону роста обеих осей.
    // Первая зона: плитки от (-2, -2) до (2, 1); город Три Камня стоит на стыке (0, 0), (-1, 0), (0, -1), (-1, -1).
    struct Tile
    {
        std::int32_t x = 0;
        std::int32_t y = 0;

        static constexpr float kSize = TerrainNode::kPatchSize * TerrainNode::kPatchesPerSide;

        // "ffffffffx00000000" — так названы ресурсы плитки (-1, 0): сама TerrainNode и карты смешивания
        [[nodiscard]] std::string token() const
        {
            return std::format("{:08x}x{:08x}", static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
        }

        // пакет плитки в maps.upak: "world_terrainffffffffx00000000"
        [[nodiscard]] std::string package(std::string_view world) const { return std::format("{}_terrain{}", world, token()); }

        // нижний угол куска в мире: кусок k лежит в столбце k % 16 и строке k / 16
        [[nodiscard]] float patchX(std::size_t patch) const noexcept
        {
            return static_cast<float>(x) * kSize + static_cast<float>(patch % TerrainNode::kPatchesPerSide) * TerrainNode::kPatchSize;
        }
        [[nodiscard]] float patchY(std::size_t patch) const noexcept
        {
            return static_cast<float>(y) * kSize + static_cast<float>(patch / TerrainNode::kPatchesPerSide) * TerrainNode::kPatchSize;
        }

        [[nodiscard]] bool operator==(const Tile &) const = default;
    };
} // namespace terrain
