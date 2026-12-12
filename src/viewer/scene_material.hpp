#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "math.hpp"

namespace viewer
{
    // Материал сцены: какие текстуры (номера в ModelScene::textures) и с какими множителями рисовать.
    struct SceneMaterial
    {
        std::string name;
        std::string shader;
        std::vector<std::pair<std::string, std::string>> textureNames; // параметр → имя текстуры, все из материала
        std::optional<std::size_t> diffuse;
        std::optional<std::size_t> emissive;
        std::optional<std::size_t> normal;   // карта нормалей: RGB — направление в касательном пространстве
        std::optional<std::size_t> specular; // карта блеска: RGB — цвет блика, альфа — насколько блик узкий
        Vec3 specularColor{1, 1, 1};         // множитель блика (SpecularColor1)
        Vec3 emissiveColor{1, 1, 1};         // множитель свечения (EmissiveColor1; у тела Смерти 2.44)
        bool doubleSided = false;
        bool opaque = false; // альфа текстуры цвета — не вырез: у земли там свечение (DifEmisMap), у шейдеров
                             // diffspec_* — блеск (material::alphaIsCutout); дырок в таком материале нет
        bool greyPlane = false; // серая плоскость-заглушка (material::isGreyPlaneTexture): её куски не рисуются
    };
} // namespace viewer
