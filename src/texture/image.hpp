#pragma once

#include <cstdint>
#include <vector>

namespace texture
{
    // Распакованная картинка: по 4 байта на пиксель (R, G, B, A), строки сверху вниз.
    struct Image
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::vector<unsigned char> rgba;
        bool hasAlpha = false; // есть ли хоть один пиксель с альфой меньше 255
    };
} // namespace texture
