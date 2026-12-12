#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "file_reader.hpp"
#include "marked_string.hpp"

namespace terrain
{
    // Плитка земли (TerrainNode) — ресурс без подписи в пакете "<мир>_terrain<X>x<Y>" архива maps.upak.
    // Плитка — квадрат 16000×16000 единиц мира из 16×16 кусков; кусок — сетка 17×17 высот с шагом 62.5.
    //
    // Пример — world_terrain00000000x00000000:
    // Смещение    Поле              Значение    Размер
    // +0..3       version           6           4 байта
    // +4..7       layersOffset      ...         4 байта   конец списка материалов = начало слоёв кусков
    // +8          materialCount     ...         1 байт
    // +9..12      layersSize        ...         4 байта   размер блока слоёв
    // +13..16     heightsSize       295936      4 байта   256 кусков × 289 высот × 4
    // +17..20     attributesSize    591872      4 байта   256 × 289 × 8 — назначение не разобрано
    // +21..24     holesSize         8192        4 байта   256 × 32
    // +25...      имена материалов: 0xFF, u16 длина, текст — materialCount раз
    // Блок слоёв:   у каждого из 256 кусков u8 число слоёв (0 — куска нет) и столько же u8 — номера материалов
    // Блок высот:   у каждого куска 289 чисел f32, строками по 17: высота точки (столбец, строка)
    // Блок дыр:     у каждого куска 32 байта = 256 бит: бит (строка × 16 + столбец) — в клетке земли нет
    struct TerrainNode
    {
        static constexpr std::uint32_t kVersion = 6;
        static constexpr std::size_t kPatchesPerSide = 16; // кусков в плитке по стороне
        static constexpr std::size_t kPatches = kPatchesPerSide * kPatchesPerSide;
        static constexpr std::size_t kPointsPerSide = 17;  // точек высоты в куске по стороне
        static constexpr std::size_t kPoints = kPointsPerSide * kPointsPerSide;
        static constexpr std::size_t kCellsPerSide = 16;   // клеток в куске по стороне
        static constexpr float kPatchSize = 1000.0f;       // сторона куска в единицах мира
        static constexpr float kCellSize = kPatchSize / kCellsPerSide;

        std::vector<std::string> materials;             // имена описаний TerrainMaterialDesc ("Z1_Grass_A")
        std::vector<std::vector<std::uint8_t>> layers;  // у каждого куска — номера его материалов; пусто — куска нет
        std::span<const unsigned char> heights;         // kPatches × kPoints × f32
        std::span<const unsigned char> attributes;      // kPatches × kPoints × 8 байт
        std::span<const unsigned char> holes;           // kPatches × 32 байта

        // bytes должны жить дольше TerrainNode: высоты и дыры читаются из них
        explicit TerrainNode(std::span<const unsigned char> bytes)
        {
            FileReader r{bytes};
            if (const auto version = r.read_le<std::uint32_t>(); version != kVersion)
                throw std::runtime_error("TerrainNode: версия " + std::to_string(version));
            const auto layersOffset = r.read_le<std::uint32_t>();
            const auto materialCount = r.read_le<std::uint8_t>();
            const auto layersSize = r.read_le<std::uint32_t>();
            const auto heightsSize = r.read_le<std::uint32_t>();
            const auto attributesSize = r.read_le<std::uint32_t>();
            const auto holesSize = r.read_le<std::uint32_t>();
            if (heightsSize != kPatches * kPoints * 4 || attributesSize != kPatches * kPoints * 8 || holesSize != kPatches * 32)
                throw std::runtime_error("TerrainNode: размеры блоков не те, что у сетки 16×16 кусков");
            if (std::uint64_t{layersOffset} + layersSize + heightsSize + attributesSize + holesSize != bytes.size())
                throw std::runtime_error("TerrainNode: блоки не сходятся с размером ресурса");

            materials.reserve(materialCount);
            for (std::size_t i = 0; i < materialCount; ++i)
                materials.push_back(mesh::readMarkedString(r));
            if (r.tell() != layersOffset)
                throw std::runtime_error("TerrainNode: список материалов кончился не там, где начинаются слои");

            layers.resize(kPatches);
            for (auto &patch : layers)
            {
                patch.resize(r.read_le<std::uint8_t>());
                for (auto &material : patch)
                    if (material = r.read_le<std::uint8_t>(); material >= materialCount)
                        throw std::runtime_error("TerrainNode: у куска материал с номером вне списка");
            }
            if (r.tell() != std::size_t{layersOffset} + layersSize)
                throw std::runtime_error("TerrainNode: блок слоёв разобран не до конца");

            heights = r.next(heightsSize);
            attributes = r.next(attributesSize);
            holes = r.next(holesSize);
        }

        // высота точки куска: column и row — от 0 до 16
        [[nodiscard]] float height(std::size_t patch, std::size_t column, std::size_t row) const noexcept
        {
            float value = 0;
            std::memcpy(&value, heights.data() + (patch * kPoints + row * kPointsPerSide + column) * 4, 4);
            return value; // файл и все наши машины — little-endian
        }

        // в клетке куска нет земли (там проход, здание или вода): column и row — от 0 до 15
        [[nodiscard]] bool hole(std::size_t patch, std::size_t column, std::size_t row) const noexcept
        {
            const auto bit = row * kCellsPerSide + column;
            return (holes[patch * 32 + bit / 8] >> (bit % 8)) & 1;
        }
    };
} // namespace terrain
