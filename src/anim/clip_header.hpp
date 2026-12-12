#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>

#include "file_reader.hpp"

namespace anim
{
    // Заголовок клипа анимации (ресурс с подписью "ANM"), 16 байт.
    //
    // Пример — D_Ledge_Jump_Up_Rt_LandUp из пакета death (10208 байт):
    // Смещение   Поле          Значение        Размер
    // +0..2      подпись       "ANM"           3 байта
    // +3         unknown1      1               1 байт    у всех клипов Смерти 1
    // +4         unknown2      0               1 байт    у всех клипов Смерти 0
    // +5         fps           30              1 байт    кадров в секунду
    // +6..7      frameCount    35              2 байта   длина клипа в кадрах
    // +8..11     dataLength    10192           4 байта   всё после заголовка: 16 + 10192 = размер ресурса
    // +12..15    unknown3      0               4 байта
    struct ClipHeader
    {
        static constexpr std::size_t kSize = 16;

        std::uint8_t unknown1 = 0;
        std::uint8_t unknown2 = 0;
        std::uint8_t fps = 0;
        std::uint16_t frameCount = 0;
        std::uint32_t dataLength = 0;
        std::uint32_t unknown3 = 0;

        ClipHeader() = default;

        explicit ClipHeader(FileReader &r)
        {
            if (r.next_string(3) != "ANM")
                throw std::runtime_error("ANM: неверная подпись");
            unknown1 = r.read_le<std::uint8_t>();
            unknown2 = r.read_le<std::uint8_t>();
            fps = r.read_le<std::uint8_t>();
            frameCount = r.read_le<std::uint16_t>();
            dataLength = r.read_le<std::uint32_t>();
            unknown3 = r.read_le<std::uint32_t>();
            if (fps == 0 || frameCount == 0)
                throw std::runtime_error("ANM: нулевая частота или длина клипа");
        }

        [[nodiscard]] float seconds() const noexcept { return static_cast<float>(frameCount) / static_cast<float>(fps); }
    };
} // namespace anim
