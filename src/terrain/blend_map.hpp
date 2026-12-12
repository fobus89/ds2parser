#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

#include "dds_header.hpp"
#include "file_reader.hpp"
#include "terrain_node.hpp"

namespace terrain
{
    // Карта смешивания плитки: какой из четырёх материалов куска где лежит.
    // Ресурс DDS "<X>x<Y>_cbla_16bit" в пакете плитки: 1024×1024 точки без сжатия, по 16 бит (A4 R4 G4 B4),
    // то есть 64×64 точки на кусок и 4×4 на клетку. Рядом лежит уменьшенная "<X>x<Y>_cbla_lores_16bit" (256×256).
    //
    // Точка: R, G, B (0..15) — веса второго, третьего и четвёртого материалов куска; первому достаётся
    // остаток до 15. Альфа всегда 0. Проверено на плитке (0, 0) первой зоны: сумма R+G+B нигде не больше 15,
    // а блок точек куска с номером k лежит в столбце k % 16 и строке k / 16 без переворотов — там, где куска
    // нет (205 из 256), карта пустая, а где есть — ни разу. Какой канал какому материалу отвечает,
    // взято по порядку каналов и на глаз не проверено.
    struct BlendMap
    {
        std::size_t size = 0;                  // сторона в точках
        std::span<const unsigned char> pixels; // size × size × u16, строка за строкой

        // dds должен жить дольше BlendMap
        explicit BlendMap(std::span<const unsigned char> dds)
        {
            FileReader r{dds};
            const texture::DdsHeader header{r};
            static constexpr std::array<std::uint32_t, 3> kMasks{0xF00, 0xF0, 0xF};
            if (header.bitCount != 16 || header.masks[0] != kMasks[0] || header.masks[1] != kMasks[1] ||
                header.masks[2] != kMasks[2])
                throw std::runtime_error("карта смешивания: ждали 16 бит A4R4G4B4");
            const std::size_t cells = TerrainNode::kPatchesPerSide * TerrainNode::kCellsPerSide;
            if (header.width != header.height || header.width == 0 || header.width % cells != 0)
                throw std::runtime_error("карта смешивания: размер " + std::to_string(header.width) + "×" +
                                         std::to_string(header.height));
            size = header.width;
            pixels = r.next(size * size * 2); // дальше в ресурсе — уменьшенные копии, они не нужны
        }

        // веса четырёх материалов куска в точке карты; в сумме 15
        [[nodiscard]] std::array<std::uint8_t, 4> weights(std::size_t x, std::size_t y) const noexcept
        {
            const auto *p = pixels.data() + (y * size + x) * 2;
            const unsigned value = p[0] | (p[1] << 8);
            const std::uint8_t second = (value >> 8) & 15, third = (value >> 4) & 15, fourth = value & 15;
            const int first = 15 - second - third - fourth;
            return {static_cast<std::uint8_t>(first > 0 ? first : 0), second, third, fourth};
        }

        // Веса четырёх материалов куска в точке сетки (угол клетки): column и row — от 0 до 16.
        // Среднее четырёх точек карты вокруг угла; у края куска — только точки самого куска. В сумме 1.
        [[nodiscard]] std::array<float, 4> pointWeights(std::size_t patch, std::size_t column, std::size_t row) const noexcept
        {
            const std::size_t perCell = size / (TerrainNode::kPatchesPerSide * TerrainNode::kCellsPerSide);
            const std::size_t perPatch = perCell * TerrainNode::kCellsPerSide;
            const std::size_t x0 = (patch % TerrainNode::kPatchesPerSide) * perPatch;
            const std::size_t y0 = (patch / TerrainNode::kPatchesPerSide) * perPatch;
            const std::size_t cx = column * perCell, cy = row * perCell; // угол в точках карты внутри куска
            std::array<float, 4> sum{};
            for (const std::size_t y : {cy == 0 ? cy : cy - 1, cy < perPatch ? cy : cy - 1})
                for (const std::size_t x : {cx == 0 ? cx : cx - 1, cx < perPatch ? cx : cx - 1})
                {
                    const auto w = weights(x0 + x, y0 + y);
                    for (std::size_t i = 0; i < 4; ++i)
                        sum[i] += w[i];
                }
            float total = sum[0] + sum[1] + sum[2] + sum[3];
            if (total <= 0)
                return {1, 0, 0, 0};
            for (auto &w : sum)
                w /= total;
            return sum;
        }

        // какой из четырёх материалов куска главный в клетке: column и row — от 0 до 15
        [[nodiscard]] std::size_t mainLayer(std::size_t patch, std::size_t column, std::size_t row) const noexcept
        {
            const std::size_t perCell = size / (TerrainNode::kPatchesPerSide * TerrainNode::kCellsPerSide);
            const std::size_t x0 = ((patch % TerrainNode::kPatchesPerSide) * TerrainNode::kCellsPerSide + column) * perCell;
            const std::size_t y0 = ((patch / TerrainNode::kPatchesPerSide) * TerrainNode::kCellsPerSide + row) * perCell;
            std::array<unsigned, 4> sum{};
            for (std::size_t y = 0; y < perCell; ++y)
                for (std::size_t x = 0; x < perCell; ++x)
                {
                    const auto w = weights(x0 + x, y0 + y);
                    for (std::size_t i = 0; i < 4; ++i)
                        sum[i] += w[i];
                }
            std::size_t best = 0;
            for (std::size_t i = 1; i < 4; ++i)
                if (sum[i] > sum[best])
                    best = i;
            return best;
        }
    };
} // namespace terrain
