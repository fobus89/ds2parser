#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "math3d.hpp"

namespace skeleton
{
    // Узел скелета: кость или просто точка привязки (к узлам крепятся статичные части).
    //
    // В описании модели (BOD класса Object3D) это объект Node3D:
    //   Name     = "Bone_Chair_Root"
    //   Position = [x, y, z]        нет свойства — нули
    //   Rotation = [x, y, z]        углы в градусах; нет свойства — нули
    //   Scale    = [x, y, z]        нет свойства — единицы
    //   Children = [Node3D, ...]
    // Position, Rotation и Scale заданы относительно родителя.
    struct Node
    {
        std::string name;
        math3d::Vec3 position{};
        math3d::Vec3 rotation{};
        math3d::Vec3 scale{1, 1, 1};
        std::optional<std::size_t> parent; // номер в Skeleton::nodes; у корня нет
        math3d::Mat4 world{};              // узел → пространство модели (поза покоя)
    };
} // namespace skeleton
