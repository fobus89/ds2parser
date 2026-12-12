#pragma once

#include <string_view>

namespace material
{
    // Смешивание двух текстур по вершинам (шейдеры *_vertblend*): склоны, тропы и стены, где трава переходит
    // в камень или камень в мох. Первая текстура (DiffuseMap1, NormalMap1) кладётся по первым UV, вторая
    // (DiffuseMap2, NormalMap2) — по вторым UV; доля первой — альфа цвета вершины, RGB цвета — затенение.
    //
    // Пример — glomm_82d7c35a в долине (world_z1_os_03, шейдер diffspec_norm_vertblend_normdetail):
    //   DiffuseMap1 = Z1_grass_diff          NormalMap1 = Z1_grass_norm
    //   DiffuseMap2 = Z1_CliffRocks_Tiling_Diff   NormalMap2 = Z1_CliffRocks_Tiling_Norm
    //   цвет вершины: RGB 255, альфа 0…255 (в среднем 138); вторые UV свои (6.2…12.2), не копия первых
    //
    // Какая текстура за альфой — проверено по наклону (build/claude_test/blendcheck_dev <комната> <материал>):
    // у травы с камнем на ровном (|n.z| > 0.8) альфа в среднем 175…198, на крутом (|n.z| < 0.4) — 62…93,
    // то есть альфа — трава, первая текстура. У камня с мхом (glomm_64308e6b) так же: ровное 145…159, крутое
    // 38…46 — альфа у первой текстуры, мох по крутому. Кадром из игры не проверено.
    [[nodiscard]] inline bool isVertexBlendShader(std::string_view shader) noexcept
    {
        return shader.find("vertblend") != std::string_view::npos;
    }
} // namespace material
