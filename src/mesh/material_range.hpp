#pragma once

#include <cstdint>
#include <string>

#include "file_reader.hpp"
#include "marked_string.hpp"

namespace mesh
{
    // Какой кусок части рисуется каким материалом.
    //
    // Пример — часть 0 меша death (руки Жнеца), два материала:
    // name                    unknown0 unknown1 vertexCount vertexStart indexCount indexStart
    // "vfx_ReaperArms_Solid"  0        0        1853        0           7974       0
    // "vfx_ReaperArms_Ghost"  1        0        1907        1853        8070       7974
    //
    // name — имя ресурса-материала (BOD класса Material) в пакете меша.
    // Диапазоны материалов идут подряд и вместе покрывают все индексы части.
    struct MaterialRange
    {
        std::string name;
        std::uint32_t unknown0 = 0;
        std::uint32_t unknown1 = 0;
        std::uint32_t vertexCount = 0; // сколько вершин использует материал
        std::uint32_t vertexStart = 0; // первая из них
        std::uint32_t indexCount = 0;  // сколько индексов (треугольников × 3)
        std::uint32_t indexStart = 0;  // первый индекс в Part::indices

        explicit MaterialRange(FileReader &r)
        {
            name = readMarkedString(r);
            unknown0 = r.read_le<std::uint32_t>();
            unknown1 = r.read_le<std::uint32_t>();
            vertexCount = r.read_le<std::uint32_t>();
            vertexStart = r.read_le<std::uint32_t>();
            indexCount = r.read_le<std::uint32_t>();
            indexStart = r.read_le<std::uint32_t>();
        }
    };
} // namespace mesh
