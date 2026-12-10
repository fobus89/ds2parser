#pragma once

#include <array>
#include <cmath>

// Минимум трёхмерной математики: вектор из трёх чисел и матрица 4×4.
namespace math3d
{
    struct Vec3
    {
        float x = 0, y = 0, z = 0;

        friend constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
        friend constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
        friend constexpr Vec3 operator*(Vec3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
    };

    [[nodiscard]] constexpr float dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

    [[nodiscard]] constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }

    [[nodiscard]] inline float length(Vec3 v) noexcept { return std::sqrt(dot(v, v)); }

    [[nodiscard]] inline Vec3 normalize(Vec3 v) noexcept
    {
        const float len = length(v);
        return len > 0 ? v * (1.0f / len) : v;
    }

    // Матрица 4×4 по столбцам, как ждёт OpenGL: m[столбец * 4 + строка].
    using Mat4 = std::array<float, 16>;

    [[nodiscard]] constexpr Mat4 multiply(const Mat4 &a, const Mat4 &b) noexcept
    {
        Mat4 out{};
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 4; ++row)
                for (int k = 0; k < 4; ++k)
                    out[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
        return out;
    }

    // точка p после преобразования m (с переносом)
    [[nodiscard]] constexpr Vec3 transformPoint(const Mat4 &m, Vec3 p) noexcept
    {
        return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
                m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
    }

    // направление d после преобразования m (без переноса)
    [[nodiscard]] constexpr Vec3 transformDirection(const Mat4 &m, Vec3 d) noexcept
    {
        return {m[0] * d.x + m[4] * d.y + m[8] * d.z, m[1] * d.x + m[5] * d.y + m[9] * d.z,
                m[2] * d.x + m[6] * d.y + m[10] * d.z};
    }

    // Перенос, поворот и масштаб одной матрицей. Углы — в градусах; порядок поворотов:
    // сначала вокруг X, потом Y, потом Z (так записаны узлы скелета в игре).
    [[nodiscard]] inline Mat4 compose(Vec3 position, Vec3 degrees, Vec3 scale) noexcept
    {
        constexpr float kRadians = 3.14159265358979323846f / 180.0f;
        const float cx = std::cos(degrees.x * kRadians), sx = std::sin(degrees.x * kRadians);
        const float cy = std::cos(degrees.y * kRadians), sy = std::sin(degrees.y * kRadians);
        const float cz = std::cos(degrees.z * kRadians), sz = std::sin(degrees.z * kRadians);
        return {cz * cy * scale.x, sz * cy * scale.x, -sy * scale.x, 0,
                (cz * sy * sx - sz * cx) * scale.y, (sz * sy * sx + cz * cx) * scale.y, cy * sx * scale.y, 0,
                (cz * sy * cx + sz * sx) * scale.z, (sz * sy * cx - cz * sx) * scale.z, cy * cx * scale.z, 0,
                position.x, position.y, position.z, 1};
    }

    // перспектива: угол обзора по вертикали в радианах
    [[nodiscard]] inline Mat4 perspective(float fovY, float aspect, float zNear, float zFar) noexcept
    {
        const float f = 1.0f / std::tan(fovY / 2);
        Mat4 m{};
        m[0] = f / aspect;
        m[5] = f;
        m[10] = (zFar + zNear) / (zNear - zFar);
        m[11] = -1;
        m[14] = 2 * zFar * zNear / (zNear - zFar);
        return m;
    }

    // камера в точке eye смотрит на target; up — где верх
    [[nodiscard]] inline Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) noexcept
    {
        const Vec3 forward = normalize(target - eye);
        const Vec3 right = normalize(cross(forward, up));
        const Vec3 above = cross(right, forward);
        return {right.x, above.x, -forward.x, 0,
                right.y, above.y, -forward.y, 0,
                right.z, above.z, -forward.z, 0,
                -dot(right, eye), -dot(above, eye), dot(forward, eye), 1};
    }
} // namespace math3d
