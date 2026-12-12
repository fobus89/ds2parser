#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "draw_range.hpp"
#include "math.hpp"
#include "part_placement.hpp"

namespace viewer
{
    // Одна часть меша, стоящая в сцене: геометрия, место и материалы.
    struct ScenePart
    {
        std::string label;   // "armor/base_bodya #0"
        std::string refNode; // узел скелета из описания
        bool skinned = false;
        bool effect = false; // все материалы — эффекты или теневая геометрия (material::isHelperShader); по умолчанию скрыта
        bool visible = true;
        std::size_t vertexCount = 0;
        std::size_t triangleCount = 0;
        std::size_t mesh = 0;            // номер в ModelScene::meshes; у повторов (дерево в комнате) он общий
        assets::PartPlacement placement; // матрицы части в текущей позе скелета
        Vec3 boundsMin{};                // коробка вокруг части в позе, в которой она загружена
        Vec3 boundsMax{};
        std::vector<DrawRange> ranges;
    };
} // namespace viewer
