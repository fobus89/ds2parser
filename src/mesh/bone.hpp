#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "file_reader.hpp"
#include "marked_string.hpp"

namespace mesh
{
    // Кость части меша. Вершина ссылается на кости части по номеру (Vertex::joints).
    //
    // Пример — первая кость death_head, часть 0:
    // Поле           Значение                              Размер
    // name           "Bone_Head"                           3 + длина
    // inverseBind    матрица 4×4, см. ниже                 64 байта
    // unknown        208                                   4 байта
    //
    // inverseBind переводит точку из пространства модели в пространство кости (поза привязки).
    // Записана по строкам, перенос — в последней строке (векторы-строки, как в Direct3D):
    //    0      1      0.001  0
    //    0.13  -0.001  0.992  0
    //    0.992  0     -0.13   0
    //  -57.891 -0.017  7.621  1
    struct Bone
    {
        std::string name;
        std::array<float, 16> inverseBind{};
        std::uint32_t unknown = 0; // у одной и той же кости одинаков во всех частях

        explicit Bone(FileReader &r)
        {
            name = readMarkedString(r);
            for (auto &value : inverseBind)
                value = r.read_le<float>();
            unknown = r.read_le<std::uint32_t>();
        }
    };
} // namespace mesh
