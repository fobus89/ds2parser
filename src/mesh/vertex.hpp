#pragma once

#include <array>
#include <cstdint>

namespace mesh
{
    // Одна вершина, собранная из потоков части (см. part.hpp).
    // Координаты — в пространстве модели, в позе привязки; ось Z смотрит вверх.
    struct Vertex
    {
        std::array<float, 3> position{};
        std::array<float, 3> normal{};
        std::array<float, 4> tangent{};      // w = ±1: знак битангенты
        std::array<float, 2> uv0{};          // v лежит в [-1, 0]: в текстуре это 1 + v (0 — верх картинки)
        std::array<float, 2> uv1{};
        std::uint32_t color = 0xFFFFFFFF;
        std::array<float, 4> weights{};      // только у Skinned: веса костей, в сумме 1
        std::array<std::uint8_t, 4> joints{}; // только у Skinned: номера костей в Part::bones
        std::uint32_t influenceCount = 0;    // только у Skinned: сколько костей влияет (1..4)
    };
} // namespace mesh
