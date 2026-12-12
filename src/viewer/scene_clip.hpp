#pragma once

#include <string>
#include <vector>

#include "clip_header.hpp"

namespace viewer
{
    // Клип анимации модели. Хранится как лежит в пакете (сжатые ключи, у Смерти ~10 КБ на клип)
    // и разбирается в anim::Clip, только когда его выбрали.
    struct SceneClip
    {
        std::string name;                 // "D_Ledge_Jump_Up_Rt_LandUp"
        std::string list;                 // из какого списка анимаций пришёл
        anim::ClipHeader header;          // длина и частота кадров — для списка
        std::vector<unsigned char> bytes; // ресурс ANM целиком
    };
} // namespace viewer
