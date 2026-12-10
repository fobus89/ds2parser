#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace upak
{
    // Один ресурс пакета: хеш имени, размер и место в распакованных данных.
    // Ресурсы лежат в распакованных данных подряд, в порядке таблицы.
    struct ResourceEntry
    {
        std::size_t index = 0;
        std::uint64_t hash = 0;                // resourceNameHash(имя)
        std::uint32_t size = 0;                // размер распакованных данных
        std::size_t offset = 0;                // смещение в распакованных данных пакета
        std::vector<std::uint8_t> metadata;    // назначение не установлено (у меша — копия начала заголовка)
        std::uint32_t blockOffset = 0;         // из хвоста таблицы; при kBlockPerResource — где начинается
                                               // блок ресурса (от начала пакета), иначе смысл не установлен
    };
} // namespace upak
