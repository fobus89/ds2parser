#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

#include "gl.hpp"
#include "math.hpp"
#include "part.hpp"

namespace viewer
{
    // Часть меша на видеокарте: буфер вершин и буфер индексов.
    //
    // Вершина — 48 байт у статичной части и 68 у части с костями:
    //   позиция     3 × float    как в файле: в позе привязки (Skinned) или в координатах узла (Static)
    //   нормаль     3 × float
    //   касательная 4 × float    направление роста u на поверхности; w = ±1 — знак битангенты (для карт нормалей)
    //   UV          2 × float
    //   веса        4 × float    только у части с костями: веса костей
    //   кости       4 × u8       только у части с костями: номера матриц в PartPlacement::matrices()
    // На место вершину ставит шейдер: сумма вес × матрица. Поэтому анимация не трогает буфер —
    // каждый кадр меняются только матрицы, а одна геометрия может стоять во многих местах
    // (дерево в комнате): у каждого места свои матрицы (assets::PartPlacement).
    // Вершины без весов остаются как записаны. Статичной части веса не нужны: её ставит одна матрица узла.
    // Координаты как в игре (Z вверх), треугольники — с обходом по часовой стрелке.
    class GpuMesh
    {
    public:
        explicit GpuMesh(const mesh::Part &part)
        {
            const bool skinned = part.kind == mesh::Part::Kind::Skinned;
            const std::size_t stride = kBaseBytes + (skinned ? kSkinBytes : 0);
            std::vector<unsigned char> vertices(std::size_t{part.vertexCount} * stride);
            for (std::size_t i = 0; i < part.vertexCount; ++i)
            {
                const auto v = part.vertex(i);
                auto *out = vertices.data() + i * stride;
                // v в файле лежит в [-1, 0]; текстура повторяется, поэтому сдвиг на 1 не нужен
                const float base[12] = {v.position[0], v.position[1], v.position[2], v.normal[0],  v.normal[1], v.normal[2],
                                        v.tangent[0],  v.tangent[1],  v.tangent[2],  v.tangent[3], v.uv0[0],    v.uv0[1]};
                std::memcpy(out, base, kBaseBytes);
                if (!skinned)
                    continue;
                float weights[4] = {};
                std::uint8_t joints[4] = {};
                for (std::size_t k = 0; k < 4; ++k)
                    if (v.weights[k] > 0 && v.joints[k] < part.bones.size())
                    {
                        weights[k] = v.weights[k];
                        joints[k] = v.joints[k];
                    }
                std::memcpy(out + kBaseBytes, weights, sizeof(weights));
                std::memcpy(out + kBaseBytes + sizeof(weights), joints, sizeof(joints));
            }
            std::vector<std::uint16_t> indices(part.indexCount);
            for (std::size_t i = 0; i < indices.size(); ++i)
                indices[i] = part.index(i);
            upload(std::as_bytes(std::span{vertices}), indices, stride, skinned);
        }

        // Готовая статичная геометрия: вершины по 12 чисел float в порядке, описанном выше
        // (так приходит земля — terrain::PatchMesh).
        GpuMesh(std::span<const float> vertices, std::span<const std::uint16_t> indices)
        {
            upload(std::as_bytes(vertices), indices, kBaseBytes, false);
        }

        ~GpuMesh()
        {
            glDeleteBuffers(1, &vertexBuffer_);
            glDeleteBuffers(1, &indexBuffer_);
            glDeleteVertexArrays(1, &vertexArray_);
        }

        GpuMesh(GpuMesh &&other) noexcept { *this = std::move(other); }
        GpuMesh &operator=(GpuMesh &&other) noexcept
        {
            std::swap(vertexArray_, other.vertexArray_);
            std::swap(vertexBuffer_, other.vertexBuffer_);
            std::swap(indexBuffer_, other.indexBuffer_);
            return *this;
        }

        // нарисовать кусок: indexCount индексов, начиная с indexStart
        void draw(std::size_t indexStart, std::size_t indexCount) const noexcept
        {
            glBindVertexArray(vertexArray_);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indexCount), GL_UNSIGNED_SHORT,
                           reinterpret_cast<const void *>(indexStart * sizeof(std::uint16_t)));
        }

    private:
        void upload(std::span<const std::byte> vertices, std::span<const std::uint16_t> indices, std::size_t stride,
                    bool skinned)
        {
            glGenVertexArrays(1, &vertexArray_);
            glGenBuffers(1, &vertexBuffer_);
            glGenBuffers(1, &indexBuffer_);
            glBindVertexArray(vertexArray_);
            glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size()), vertices.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint16_t)),
                         indices.data(), GL_STATIC_DRAW);

            // номера полей — как в шейдере модели (Renderer): 0 позиция, 1 нормаль, 2 UV, 3 веса, 4 кости, 5 касательная
            const auto floats = [stride](GLuint field, GLint count, std::size_t offsetBytes) {
                glEnableVertexAttribArray(field);
                glVertexAttribPointer(field, count, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(stride),
                                      reinterpret_cast<const void *>(offsetBytes));
            };
            floats(0, 3, 0);
            floats(1, 3, 3 * sizeof(float));
            floats(5, 4, 6 * sizeof(float));
            floats(2, 2, 10 * sizeof(float));
            if (skinned)
            {
                floats(3, 4, kBaseBytes);
                glEnableVertexAttribArray(4); // кости — целые числа
                glVertexAttribIPointer(4, 4, GL_UNSIGNED_BYTE, static_cast<GLsizei>(stride),
                                       reinterpret_cast<const void *>(kBaseBytes + 4 * sizeof(float)));
            }
            glBindVertexArray(0);
        }

        static constexpr std::size_t kBaseBytes = 12 * sizeof(float);    // позиция, нормаль, касательная, UV
        static constexpr std::size_t kSkinBytes = 4 * sizeof(float) + 4; // веса и номера костей

        GLuint vertexArray_ = 0;
        GLuint vertexBuffer_ = 0;
        GLuint indexBuffer_ = 0;
    };
} // namespace viewer
