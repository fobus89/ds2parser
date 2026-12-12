#pragma once

#include <algorithm>
#include <cctype>
#include <string_view>

namespace material
{
    // Шейдеры, которыми рисуется не сам предмет, а что-то вокруг него. Части меша, у которых
    // все материалы такие, вьювер по умолчанию прячет, а экспорт пропускает.
    //   vfx_*  — эффекты: призрачные руки Жнеца над Смертью, облака, вода, туман;
    //   white  — теневая геометрия: грубая копия здания без текстур, в игре она только отбрасывает тень
    //            (меши Z3_CI_Streets_01_Shadow, материалы ShadowGeo; в комнатах Земли — 38 846 треугольников).
    [[nodiscard]] inline bool isHelperShader(std::string_view shader) noexcept
    {
        return shader.starts_with("vfx_") || shader == "white";
    }

    // Серая плоскость-заглушка: обычный шейдер (diff, diff_unlit) с серой текстурой, материалы
    // GBL_greyPlane и GBL_GreyPlane_unlit. Текстура зовётся двумя именами:
    //   vfx_grey_diff  несколько треугольников внутри общего меша комнаты
    //   grey_diff      отдельные плоскости gbl_shadowplane (в туннеле Z1_LD_TnTw — пять штук по 15 м)
    // Без тумана игры они рисуются серыми прямоугольниками под скалами и в проходах. Зачем они игре, точно
    // не установлено (похоже, закрывают пустоту и свет), поэтому такие куски не рисуются и в экспорт не идут.
    [[nodiscard]] inline bool isGreyPlaneTexture(std::string_view texture) noexcept
    {
        static constexpr std::string_view kNames[]{"vfx_grey_diff", "grey_diff"};
        return std::ranges::any_of(kNames, [texture](std::string_view name) {
            return std::ranges::equal(texture, name, [](unsigned char a, unsigned char b) { return std::tolower(a) == b; });
        });
    }
} // namespace material
