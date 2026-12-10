#pragma once

#include <algorithm>
#include <cmath>

#include "math.hpp"

namespace viewer
{
    // Камера, которая летает вокруг точки target. Ось Z — вверх, как в игре.
    //   yaw   — поворот вокруг Z, pitch — наклон вверх-вниз (радианы),
    //   distance — расстояние до target.
    struct Camera
    {
        Vec3 target{};
        float distance = 100;
        float yaw = 0.6f;
        float pitch = 0.2f;
        float fovY = 0.7f; // около 40 градусов

        // поставить камеру так, чтобы коробка min..max целиком попала в кадр
        void frame(Vec3 boundsMin, Vec3 boundsMax) noexcept
        {
            target = (boundsMin + boundsMax) * 0.5f;
            const float radius = (std::max)(length(boundsMax - boundsMin) * 0.5f, 0.001f);
            distance = radius / std::sin(fovY / 2) * 1.1f;
        }

        // dx, dy — сдвиг мыши. Модель поворачивается вслед за мышью: тянешь вправо — ближняя
        // сторона уходит вправо (камера при этом облетает модель влево), тянешь вниз — видно верх.
        void rotate(float dx, float dy) noexcept
        {
            yaw += dx * 0.008f;
            pitch = std::clamp(pitch + dy * 0.008f, -1.5f, 1.5f);
        }

        // steps — щелчки колеса: вперёд ближе, назад дальше
        void zoom(float steps) noexcept { distance = (std::max)(distance * std::pow(0.88f, steps), 0.01f); }

        // сдвиг в плоскости экрана; viewportHeight — высота 3D-окна в тех же единицах, что dx и dy
        void pan(float dx, float dy, float viewportHeight) noexcept
        {
            const float unitsPerPixel = 2 * distance * std::tan(fovY / 2) / (std::max)(viewportHeight, 1.0f);
            const Vec3 forward = normalize(target - eye());
            const Vec3 right = normalize(cross(forward, Vec3{0, 0, 1}));
            const Vec3 above = cross(right, forward);
            target = target - right * (dx * unitsPerPixel) + above * (dy * unitsPerPixel);
        }

        // Лицо моделей смотрит по +Y, поэтому при yaw = 0 камера стоит на +Y и смотрит назад.
        [[nodiscard]] Vec3 eye() const noexcept
        {
            const Vec3 direction{std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
            return target + direction * distance;
        }

        [[nodiscard]] Mat4 view() const noexcept { return lookAt(eye(), target, {0, 0, 1}); }

        [[nodiscard]] Mat4 projection(float aspect) const noexcept
        {
            return perspective(fovY, aspect, distance * 0.02f, distance * 50);
        }
    };
} // namespace viewer
