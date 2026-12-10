#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "gl.hpp"
#include "math.hpp"
#include "part.hpp"
#include "part_placement.hpp"

namespace viewer
{
    // Часть меша на видеокарте: буфер вершин (позиция, нормаль, UV — 32 байта) и буфер индексов.
    // Координаты остаются как в игре (Z вверх), треугольники — с обходом по часовой стрелке.
    class GpuMesh
    {
    public:
        // placement ставит вершины на место в модели (поза покоя скелета)
        GpuMesh(const mesh::Part &part, const assets::PartPlacement &placement)
        {
            std::vector<float> vertices;
            vertices.reserve(std::size_t{part.vertexCount} * 8);
            for (std::size_t i = 0; i < part.vertexCount; ++i)
            {
                const auto v = part.vertex(i);
                Vec3 p{}, n{}, tangent{};
                placement.apply(v, p, n, tangent);
                // v в файле лежит в [-1, 0]; текстура повторяется, поэтому сдвиг на 1 не нужен
                vertices.insert(vertices.end(), {p.x, p.y, p.z, n.x, n.y, n.z, v.uv0[0], v.uv0[1]});
                if (i == 0)
                    boundsMin_ = boundsMax_ = p;
                boundsMin_ = {(std::min)(boundsMin_.x, p.x), (std::min)(boundsMin_.y, p.y), (std::min)(boundsMin_.z, p.z)};
                boundsMax_ = {(std::max)(boundsMax_.x, p.x), (std::max)(boundsMax_.y, p.y), (std::max)(boundsMax_.z, p.z)};
            }
            std::vector<std::uint16_t> indices(part.indexCount);
            for (std::size_t i = 0; i < indices.size(); ++i)
                indices[i] = part.index(i);

            glGenVertexArrays(1, &vertexArray_);
            glGenBuffers(1, &vertexBuffer_);
            glGenBuffers(1, &indexBuffer_);
            glBindVertexArray(vertexArray_);
            glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)), vertices.data(),
                         GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint16_t)),
                         indices.data(), GL_STATIC_DRAW);

            const GLsizei stride = 8 * sizeof(float);
            const auto offset = [](std::size_t floats) { return reinterpret_cast<const void *>(floats * sizeof(float)); };
            glEnableVertexAttribArray(0); // позиция
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, offset(0));
            glEnableVertexAttribArray(1); // нормаль
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, offset(3));
            glEnableVertexAttribArray(2); // UV
            glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, offset(6));
            glBindVertexArray(0);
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
            std::swap(boundsMin_, other.boundsMin_);
            std::swap(boundsMax_, other.boundsMax_);
            return *this;
        }

        // нарисовать кусок: indexCount индексов, начиная с indexStart
        void draw(std::size_t indexStart, std::size_t indexCount) const noexcept
        {
            glBindVertexArray(vertexArray_);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indexCount), GL_UNSIGNED_SHORT,
                           reinterpret_cast<const void *>(indexStart * sizeof(std::uint16_t)));
        }

        [[nodiscard]] Vec3 boundsMin() const noexcept { return boundsMin_; }
        [[nodiscard]] Vec3 boundsMax() const noexcept { return boundsMax_; }

    private:
        GLuint vertexArray_ = 0;
        GLuint vertexBuffer_ = 0;
        GLuint indexBuffer_ = 0;
        Vec3 boundsMin_{};
        Vec3 boundsMax_{};
    };
} // namespace viewer
