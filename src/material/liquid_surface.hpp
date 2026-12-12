#pragma once

#include <array>
#include <string>
#include <string_view>

#include "material.hpp"

namespace material
{
    // Шейдеры поверхностей воды и лавы. Имена начинаются с vfx_, как у эффектов, но это не эффект,
    // а пол бассейна: без него на месте лавы и воды в комнате дыра (туннель Z1_LD_TnTw у южных ворот
    // Трёх Камней: справа от дорожки лава, слева вода с сундуком).
    //
    // Кто ими рисуется (проверено по всем комнатам игры, 96 011 расставленных объектов):
    //   vfx_water  плоскости vfx_water (263 места), vfx_water_solid (93), вода комнат (Z1_Twn_Rm02_Water)
    //   vfx_lava   плоскости vfx_lava (178 мест), лава комнат (Z1_Twn_Rm02_Lava), болото дополнения
    // Шейдером vfx_lava рисуются ещё куски лавопадов (vfx3D_Lavafall_Chunks), но там он всегда стоит
    // в одной части меша с шейдерами эффектов. Поэтому поверхность — это часть меша, у которой такие
    // шейдеры у всех материалов (см. gltf::ModelExporter::isEffect).
    [[nodiscard]] inline bool isLiquidShader(std::string_view shader) noexcept
    {
        return shader == "vfx_water" || shader == "vfx_lava";
    }

    // Как выглядит поверхность воды или лавы, если не повторять её шейдер (течение, блики, отражение).
    //
    //   vfx_water  текстуры цвета нет: цвет и непрозрачность заданы числами
    //              WaterColor   = (0.117 0.119 0.122 1)   материал vfx_water_basic
    //              WaterOpacity = 0.9
    //   vfx_lava   DiffuseMap1 = "vfx_lava_diff"; светится сама (в тёмной яме лава яркая)
    //
    // Не проверено: что vfx_lava рисуется без света сцены — шейдеров игры у нас нет, это вывод из того,
    // где он стоит. У лавы включён параметр WorldPosition: текстура в игре кладётся по координатам мира,
    // а здесь — по развёртке меша, поэтому на растянутых плоскостях рисунок крупнее.
    struct LiquidSurface
    {
        const std::string *texture = nullptr;     // картинка поверхности; nullptr — её нет (вода)
        std::array<float, 4> color{1, 1, 1, 1};   // цвет и непрозрачность (четвёртое число)
        bool glows = false;                       // светится сама, свет сцены на неё не влияет

        explicit LiquidSurface(const Material &m)
        {
            if (m.shader == "vfx_lava")
            {
                texture = m.texture("DiffuseMap1");
                glows = true;
                return;
            }
            if (const auto *water = m.vector("WaterColor"))
                color = *water;
            if (const auto *opacity = m.number("WaterOpacity"))
                color[3] = *opacity;
        }
    };
} // namespace material
