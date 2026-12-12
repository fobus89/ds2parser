#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

#include "image.hpp"

namespace texture
{
    // Уменьшить картинку вдвое по каждой стороне: пиксель результата — среднее четырёх исходных.
    // Нечётный последний ряд или столбец отбрасывается; картинка в 1 пиксель по стороне не меняется.
    [[nodiscard]] inline Image halve(const Image &source)
    {
        if (source.width < 2 || source.height < 2)
            return source;
        Image out;
        out.width = source.width / 2;
        out.height = source.height / 2;
        out.hasAlpha = source.hasAlpha;
        out.rgba.resize(std::size_t{out.width} * out.height * 4);

        const std::size_t rowBytes = std::size_t{source.width} * 4;
        auto *to = out.rgba.data();
        for (std::uint32_t y = 0; y < out.height; ++y)
        {
            const auto *top = source.rgba.data() + std::size_t{y} * 2 * rowBytes;
            const auto *bottom = top + rowBytes;
            for (std::uint32_t x = 0; x < out.width; ++x, top += 8, bottom += 8)
                for (std::size_t c = 0; c < 4; ++c)
                    *to++ = static_cast<unsigned char>((top[c] + top[c + 4] + bottom[c] + bottom[c + 4] + 2) / 4);
        }
        return out;
    }

    // уменьшать вдвое, пока большая сторона не станет не больше maxSide
    [[nodiscard]] inline Image fit(Image image, std::uint32_t maxSide)
    {
        while ((image.width > maxSide || image.height > maxSide) && image.width >= 2 && image.height >= 2)
            image = halve(image);
        return image;
    }
} // namespace texture
