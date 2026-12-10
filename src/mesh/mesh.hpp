#pragma once

#include <cstdint>
#include <cstdlib>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "file_reader.hpp"
#include "part.hpp"

namespace mesh
{
    // Меш — ресурс пакета без подписи (upak::ResourceKind::Raw).
    //
    // Пример — armor/base_bootsa (136766 байт, две части: левый и правый ботинок):
    // Смещение   Поле                  Значение      Размер
    // +0..3      dataOffset            882           4 байта   конец описаний = начало данных
    // +4..7      partCount             2             4 байта
    // +8..11     число записей         2             4 байта   = partCount
    // +12..19    indexCount            3054, 3102    4 байта на часть
    // +20..23    число записей         2             4 байта   = partCount
    // +24..31    signedVertexCount     665, 678      4 байта на часть   у частей Static — с минусом
    // +32..35    число записей         -2            4 байта   = -partCount; минус — у записи есть extraScalar
    // +36..51    extraCount, extraScalar   0, 0.0    8 байт на часть
    // +52...     описания частей (Part), подряд
    // +882...    данные частей, подряд, до конца ресурса
    //
    // Проверено на 1212 мешах каталога (5535 частей: 1298 Skinned и 4237 Static):
    // все разбираются до последнего байта, индексы не выходят за число вершин,
    // диапазоны материалов покрывают все индексы и все вершины части.
    struct Mesh
    {
        std::uint32_t dataOffset = 0;
        std::vector<Part> parts;

        explicit Mesh(std::span<const unsigned char> bytes)
        {
            FileReader r{bytes};
            dataOffset = r.read_le<std::uint32_t>();
            const auto partCount = r.read_le<std::uint32_t>();
            if (partCount == 0 || partCount > bytes.size())
                throw std::runtime_error("MESH: число частей " + std::to_string(partCount));
            parts.resize(partCount);

            expectCount(r, partCount, "индексов");
            for (auto &part : parts)
                part.indexCount = r.read_le<std::uint32_t>();

            expectCount(r, partCount, "вершин");
            for (auto &part : parts)
                part.signedVertexCount = r.read_le<std::int32_t>();

            const auto extraTable = r.read_le<std::int32_t>();
            if (static_cast<std::uint32_t>(std::abs(std::int64_t{extraTable})) != partCount)
                throw std::runtime_error("MESH: в третьей таблице " + std::to_string(extraTable) + " записей");
            for (auto &part : parts)
            {
                part.extraCount = r.read_le<std::uint32_t>();
                if (extraTable < 0)
                    part.extraScalar = r.read_le<float>();
            }

            for (auto &part : parts)
            {
                part.readDescription(r);
                const std::int64_t expected = part.kind == Part::Kind::Static ? -std::int64_t{part.vertexCount}
                                                                              : std::int64_t{part.vertexCount};
                if (part.signedVertexCount != expected)
                    throw std::runtime_error("MESH: число вершин в таблице (" + std::to_string(part.signedVertexCount) +
                                             ") не сходится с описанием части");
            }
            if (r.tell() != dataOffset)
                throw std::runtime_error("MESH: описания кончились на " + std::to_string(r.tell()) +
                                         ", а dataOffset = " + std::to_string(dataOffset));

            for (std::size_t i = 0; i < parts.size(); ++i)
            {
                if (partStart(parts[i]) != r.tell())
                    throw std::runtime_error("MESH: данные части " + std::to_string(i) + " начинаются не там");
                const auto end = i + 1 < parts.size() ? partStart(parts[i + 1]) : bytes.size();
                if (end < r.tell() || end > bytes.size())
                    throw std::runtime_error("MESH: неверная граница части " + std::to_string(i));
                parts[i].readData(r, end);
            }
        }

        // Похожи ли данные на меш: подписи у меша нет, поэтому сверяются три счётчика таблиц
        // в начале (все равны partCount). Физика Havok и SMF эту проверку не проходят.
        [[nodiscard]] static bool looksLike(std::span<const unsigned char> bytes) noexcept
        {
            const auto u32At = [&](std::size_t offset) {
                FileReader r{bytes.subspan(offset, 4)};
                return r.read_le<std::uint32_t>();
            };
            if (bytes.size() < 16)
                return false;
            const std::uint64_t dataOffset = u32At(0), partCount = u32At(4);
            const std::uint64_t tablesEnd = 20 + partCount * 12; // три счётчика и три таблицы
            if (partCount == 0 || dataOffset > bytes.size() || tablesEnd > dataOffset)
                return false;
            const auto third = static_cast<std::int32_t>(u32At(16 + partCount * 8));
            return u32At(8) == partCount && u32At(12 + partCount * 4) == partCount &&
                   static_cast<std::uint64_t>(std::abs(std::int64_t{third})) == partCount;
        }

    private:
        static void expectCount(FileReader &r, std::uint32_t partCount, const char *what)
        {
            if (const auto n = r.read_le<std::uint32_t>(); n != partCount)
                throw std::runtime_error(std::string("MESH: в таблице ") + what + " " + std::to_string(n) +
                                         " записей, а частей " + std::to_string(partCount));
        }

        [[nodiscard]] std::size_t partStart(const Part &part) const
        {
            if (part.dataOffset < 8)
                throw std::runtime_error("MESH: dataOffset части меньше 8");
            return std::size_t{dataOffset} + part.dataOffset - 8;
        }
    };
} // namespace mesh
