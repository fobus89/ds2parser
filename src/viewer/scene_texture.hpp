#pragma once

#include <optional>
#include <string>

#include "gpu_texture.hpp"
#include "package_entry.hpp"

namespace viewer
{
    // Текстура сцены на видеокарте.
    struct SceneTexture
    {
        std::string name;
        GpuTexture texture;                              // как в игре
        const manifest::PackageEntry *package = nullptr; // откуда взята — чтобы найти исходник для улучшения
        std::optional<GpuTexture> enhanced;              // после апскейла (TextureEnhancer); пока его не было — пусто
        bool color = false; // рисуется как цвет или свечение; только такие улучшает апскейлер (нормали он портит)

        // какую показывать: улучшенную, если просили и она есть
        [[nodiscard]] const GpuTexture &shown(bool wantEnhanced) const noexcept
        {
            return wantEnhanced && enhanced ? *enhanced : texture;
        }
    };
} // namespace viewer
