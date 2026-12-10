#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "file_reader.hpp"

namespace texture
{
    // Заголовок текстуры DDS — обычный формат Microsoft, 128 байт.
    //
    // Пример — armor/Base_Body_Diff (5592560 байт):
    // Смещение   Поле                Значение       Размер
    // +0..3      magic               "DDS "         4 байта
    // +4..7      headerSize          124            4 байта
    // +8..11     flags               0xA1007        4 байта
    // +12..15    height              2048           4 байта
    // +16..19    width               2048           4 байта
    // +20..23    pitchOrLinearSize                  4 байта
    // +24..27    depth               0              4 байта
    // +28..31    mipCount            12             4 байта
    // +32..75    reserved            "NVTT"...      44 байта   метка программы, сжимавшей текстуру
    // +76..79    pixelFormatSize     32             4 байта
    // +80..83    pixelFlags          0x4            4 байта   0x4 — есть fourCC; 0x80000000 — карта нормалей
    // +84..87    fourCC              "DXT5"         4 байта
    // +88..91    bitCount            0              4 байта   для несжатых: бит на пиксель
    // +92..107   маски R, G, B, A    0              16 байт   для несжатых
    // +108..127  caps, caps2..4, reserved           20 байт
    // +128...    пиксели: уровень 0 (самый большой), затем уменьшенные копии
    //
    // В проверенных текстурах: DXT1 (без альфы, 8 байт на блок 4×4) и DXT5 (с альфой, 16 байт).
    struct DdsHeader
    {
        static constexpr std::size_t kSize = 128;
        static constexpr std::string_view kMagic{"DDS "};
        static constexpr std::uint32_t kPixelFourCC = 0x4;
        static constexpr std::uint32_t kPixelNormalMap = 0x80000000;

        std::uint32_t flags = 0;
        std::uint32_t height = 0;
        std::uint32_t width = 0;
        std::uint32_t pitchOrLinearSize = 0;
        std::uint32_t depth = 0;
        std::uint32_t mipCount = 0;
        std::array<std::uint8_t, 44> reserved{};
        std::uint32_t pixelFlags = 0;
        std::string fourCC; // "DXT1", "DXT3", "DXT5"; из нулей — несжатая
        std::uint32_t bitCount = 0;
        std::array<std::uint32_t, 4> masks{}; // R, G, B, A
        std::array<std::uint32_t, 5> caps{};

        explicit DdsHeader(FileReader &r)
        {
            if (r.next_string(kMagic.size()) != kMagic)
                throw std::runtime_error("DDS: неверная подпись");
            if (const auto size = r.read_le<std::uint32_t>(); size != 124)
                throw std::runtime_error("DDS: размер заголовка " + std::to_string(size));
            flags = r.read_le<std::uint32_t>();
            height = r.read_le<std::uint32_t>();
            width = r.read_le<std::uint32_t>();
            pitchOrLinearSize = r.read_le<std::uint32_t>();
            depth = r.read_le<std::uint32_t>();
            mipCount = r.read_le<std::uint32_t>();
            r.read(reserved);
            if (const auto size = r.read_le<std::uint32_t>(); size != 32)
                throw std::runtime_error("DDS: размер описания пикселя " + std::to_string(size));
            pixelFlags = r.read_le<std::uint32_t>();
            fourCC = std::string(r.next_string(4));
            bitCount = r.read_le<std::uint32_t>();
            for (auto &mask : masks)
                mask = r.read_le<std::uint32_t>();
            for (auto &value : caps)
                value = r.read_le<std::uint32_t>();
        }

        [[nodiscard]] bool compressed() const noexcept { return (pixelFlags & kPixelFourCC) != 0; }
        [[nodiscard]] bool normalMap() const noexcept { return (pixelFlags & kPixelNormalMap) != 0; }
    };
} // namespace texture
