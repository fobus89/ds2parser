#pragma once

#include <string_view>

namespace material
{
    // Что лежит в альфе текстуры цвета (DiffuseMap1) — зависит от шейдера материала.
    //
    //   diffspec_norm_1bit_distort  папоротник, плющ, трава   альфа — вырез (1bit: пиксель либо есть, либо нет)
    //   diff_distort                щиты с дальними деревьями  альфа — вырез
    //   diffspec_norm_vertblend     тропа у пещеры Трёх Камней альфа — блеск: дырок в тропе нет
    //   diffspec_norm_normdetail    стены и полы               альфа — блеск
    //
    // В шейдерах diffspec_* блеск (spec) хранится в альфе текстуры цвета, поэтому вырезом она служит
    // только в вариантах с «1bit» в имени. У остальных шейдеров (diff, d2_character) блеск лежит
    // отдельной текстурой или его нет, и альфа цвета — вырез: волосы, рваная ткань, листва.
    //
    // Проверено на комнатах Трёх Камней (world_z1_twn*, 34 шейдера): у 1bit альфа двухцветная
    // (почти прозрачно или почти сплошь), у vertblend три четверти пикселей «прозрачны» — как вырез
    // она дала бы дыры в сплошной тропе.
    [[nodiscard]] inline bool alphaIsCutout(std::string_view shader) noexcept
    {
        return shader.find("1bit") != std::string_view::npos || !shader.starts_with("diffspec");
    }
} // namespace material
