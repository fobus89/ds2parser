#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "bone.hpp"
#include "file_reader.hpp"
#include "material_range.hpp"
#include "vertex.hpp"

namespace mesh
{
    // Часть меша: свой набор вершин, индексов, костей и материалов.
    // У ботинок Смерти частей две (левый и правый), у головы четыре (глаза, маска, волосы...).
    // Какие части рисовать, говорит описание (Object3D.Visuals: MeshName + MeshID = номер части).
    //
    // 1. ОПИСАНИЕ части (в начале меша, см. mesh.hpp). Пример — armor/base_bodya, часть 0:
    // Поле           Значение                      Размер
    // kind           1 (Skinned)                   1 байт
    // vertexCount    3844                          4 байта
    // vertexStride   64                            4 байта   размер вершины в игре; в файле потоки раздельные
    // dataOffset     8                             4 байта   данные части: Mesh::dataOffset + dataOffset - 8
    // count1         1                             4 байта   Skinned: число материалов; Static: число UV (всегда 2)
    // count2         23                            4 байта   Skinned: число костей;     Static: число материалов
    // boundsMin/Max  (-25.9 -7.1 -17.9) (26.3 6.7 17.9)  24 байта   в пространстве узла RefNode, не модели
    // кости          count × Bone                  только у Skinned
    // материалы      count × MaterialRange
    //
    // 2. ДАННЫЕ части (после всех описаний):
    // u32 размер индексов в байтах, u32 размер индекса (2), индексы u16 — тройками, по треугольнику
    // Skinned (kind 1), потоки по vertexCount записей:
    //   texcoords   20 байт: uv0 (2 f32), uv1 (2 f32), color (u32)
    //   geometry    52 байта: influenceCount (u32), position (3 f32), 1.0, normal (3 f32),
    //               ещё раз normal.z, tangent (4 f32)
    //   weights     16 байт: 4 f32
    //   joints       4 байта: 4 u8
    // Static (kind 0):
    //   positions   12 байт: position (3 f32)
    //   attributes  48 байт: normal (3 f32), tangent (4 f32), uv0 (2 f32), uv1 (2 f32), color (u32)
    //   extra       есть, если extraCount = vertexCount; 16 байт: f32, f32, f32 (целое число), 0.
    //               Назначение не установлено.
    //
    // Потоки — виды в распакованные данные ресурса (без копирования):
    // часть жива, пока жив пакет, из которого взят меш.
    struct Part
    {
        enum class Kind : std::uint8_t
        {
            Static = 0,  // без костей
            Skinned = 1, // с костями и весами
        };

        static constexpr std::size_t kTexcoordSize = 20;
        static constexpr std::size_t kGeometrySize = 52;
        static constexpr std::size_t kWeightSize = 16;
        static constexpr std::size_t kJointSize = 4;
        static constexpr std::size_t kPositionSize = 12;
        static constexpr std::size_t kAttributeSize = 48;

        // из таблиц в начале меша (см. mesh.hpp)
        std::uint32_t indexCount = 0;
        std::int32_t signedVertexCount = 0; // vertexCount со знаком: у Static — с минусом
        std::uint32_t extraCount = 0;       // 0 или vertexCount: есть ли поток extra
        float extraScalar = 0;              // 0 или 0.5; назначение не установлено

        // описание
        Kind kind = Kind::Static;
        std::uint32_t vertexCount = 0;
        std::uint32_t vertexStride = 0;
        std::uint32_t dataOffset = 0;
        std::uint32_t uvSetCount = 0; // только у Static; во всех проверенных мешах 2 (vertexStride 60)
        std::array<float, 3> boundsMin{};
        std::array<float, 3> boundsMax{};
        std::vector<Bone> bones;
        std::vector<MaterialRange> materials;

        // данные
        std::span<const unsigned char> indices;    // indexCount × u16
        std::span<const unsigned char> texcoords;  // Skinned
        std::span<const unsigned char> geometry;   // Skinned
        std::span<const unsigned char> weights;    // Skinned
        std::span<const unsigned char> joints;     // Skinned
        std::span<const unsigned char> positions;  // Static
        std::span<const unsigned char> attributes; // Static
        std::span<const unsigned char> extra;      // Static, не у всех

        // читает описание части
        void readDescription(FileReader &r)
        {
            const auto rawKind = r.read_le<std::uint8_t>();
            if (rawKind > 1)
                throw std::runtime_error("MESH: неизвестный тип части " + std::to_string(rawKind));
            kind = static_cast<Kind>(rawKind);
            vertexCount = r.read_le<std::uint32_t>();
            vertexStride = r.read_le<std::uint32_t>();
            dataOffset = r.read_le<std::uint32_t>();
            const auto count1 = r.read_le<std::uint32_t>();
            const auto count2 = r.read_le<std::uint32_t>();
            for (auto &value : boundsMin)
                value = r.read_le<float>();
            for (auto &value : boundsMax)
                value = r.read_le<float>();

            std::uint32_t boneCount = 0, materialCount = count2;
            if (kind == Kind::Skinned)
            {
                materialCount = count1;
                boneCount = count2;
                if (boneCount > 256)
                    throw std::runtime_error("MESH: костей " + std::to_string(boneCount) + ", а номер кости — u8");
            }
            else
                uvSetCount = count1;
            if (materialCount > r.remaining())
                throw std::runtime_error("MESH: число материалов больше остатка данных");

            bones.reserve(boneCount);
            for (std::uint32_t i = 0; i < boneCount; ++i)
                bones.emplace_back(r);
            materials.reserve(materialCount);
            for (std::uint32_t i = 0; i < materialCount; ++i)
                materials.emplace_back(r);
        }

        // читает данные части; end — где часть кончается
        void readData(FileReader &r, std::size_t end)
        {
            const auto indexBytes = r.read_le<std::uint32_t>();
            const auto indexSize = r.read_le<std::uint32_t>();
            if (indexSize != 2 || indexBytes != std::uint64_t{indexCount} * 2 || indexCount % 3 != 0)
                throw std::runtime_error("MESH: неожиданная запись индексов (байт " + std::to_string(indexBytes) +
                                         ", размер индекса " + std::to_string(indexSize) + ")");
            indices = r.next(indexBytes);

            const std::size_t n = vertexCount;
            if (kind == Kind::Skinned)
            {
                texcoords = r.next(n * kTexcoordSize);
                geometry = r.next(n * kGeometrySize);
                weights = r.next(n * kWeightSize);
                joints = r.next(n * kJointSize);
            }
            else
            {
                positions = r.next(n * kPositionSize);
                attributes = r.next(n * kAttributeSize);
                if (r.tell() > end)
                    throw std::runtime_error("MESH: потоки вершин выходят за конец части");
                extra = r.next(end - r.tell());
            }
            if (r.tell() != end)
                throw std::runtime_error("MESH: часть кончилась на " + std::to_string(r.tell()) + ", а должна на " +
                                         std::to_string(end));
        }

        [[nodiscard]] std::size_t triangleCount() const noexcept { return indexCount / 3; }

        [[nodiscard]] std::uint16_t index(std::size_t i) const
        {
            FileReader r{indices.subspan(i * 2, 2)};
            return r.read_le<std::uint16_t>();
        }

        [[nodiscard]] Vertex vertex(std::size_t i) const
        {
            if (i >= vertexCount)
                throw std::out_of_range("MESH: вершина " + std::to_string(i) + " из " + std::to_string(vertexCount));
            Vertex v;
            const auto floats = [](FileReader &r, auto &out) {
                for (auto &value : out)
                    value = r.read_le<float>();
            };
            if (kind == Kind::Skinned)
            {
                FileReader t{texcoords.subspan(i * kTexcoordSize, kTexcoordSize)};
                floats(t, v.uv0);
                floats(t, v.uv1);
                v.color = t.read_le<std::uint32_t>();

                FileReader g{geometry.subspan(i * kGeometrySize, kGeometrySize)};
                v.influenceCount = g.read_le<std::uint32_t>();
                floats(g, v.position);
                g.skip(4); // всегда 1.0
                floats(g, v.normal);
                g.skip(4); // повтор normal.z
                floats(g, v.tangent);

                FileReader w{weights.subspan(i * kWeightSize, kWeightSize)};
                floats(w, v.weights);
                FileReader j{joints.subspan(i * kJointSize, kJointSize)};
                for (auto &joint : v.joints)
                    joint = j.read_le<std::uint8_t>();
            }
            else
            {
                FileReader p{positions.subspan(i * kPositionSize, kPositionSize)};
                floats(p, v.position);
                FileReader a{attributes.subspan(i * kAttributeSize, kAttributeSize)};
                floats(a, v.normal);
                floats(a, v.tangent);
                floats(a, v.uv0);
                floats(a, v.uv1);
                v.color = a.read_le<std::uint32_t>();
            }
            return v;
        }
    };
} // namespace mesh
