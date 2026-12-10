#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

#include "dds_header.hpp"
#include "file_reader.hpp"
#include "image.hpp"

namespace texture
{
    // Распаковка DDS в RGBA — только самый большой уровень.
    // Нужна для экспорта (PNG внутри glTF). Вьюверу распаковка не нужна:
    // видеокарта понимает DXT напрямую, туда пиксели уходят как есть.
    //
    // Блок DXT — 4×4 пикселя:
    //   цвет (8 байт): два цвета RGB565 и 16 двухбитных номеров; ещё два цвета — смесь первых двух.
    //     У DXT1 при color0 <= color1 четвёртый цвет — прозрачный чёрный.
    //   альфа DXT5 (8 байт перед цветом): два значения и 16 трёхбитных номеров.
    //   альфа DXT3 (8 байт перед цветом): 16 значений по 4 бита.
    namespace dds_detail
    {
        using Rgba = std::array<unsigned char, 4>;

        [[nodiscard]] constexpr Rgba from565(std::uint16_t c) noexcept
        {
            const unsigned r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            return {static_cast<unsigned char>((r << 3) | (r >> 2)), static_cast<unsigned char>((g << 2) | (g >> 4)),
                    static_cast<unsigned char>((b << 3) | (b >> 2)), 255};
        }

        // цветовая часть блока → 16 пикселей
        inline void colorBlock(FileReader &r, bool allowTransparent, std::array<Rgba, 16> &out)
        {
            const auto c0 = r.read_le<std::uint16_t>();
            const auto c1 = r.read_le<std::uint16_t>();
            auto bits = r.read_le<std::uint32_t>();

            std::array<Rgba, 4> palette{from565(c0), from565(c1), Rgba{}, Rgba{}};
            const auto mix = [&](unsigned a, unsigned b, unsigned divisor) {
                Rgba m{};
                for (int i = 0; i < 3; ++i)
                    m[i] = static_cast<unsigned char>((palette[0][i] * a + palette[1][i] * b) / divisor);
                m[3] = 255;
                return m;
            };
            if (c0 > c1 || !allowTransparent)
            {
                palette[2] = mix(2, 1, 3);
                palette[3] = mix(1, 2, 3);
            }
            else
            {
                palette[2] = mix(1, 1, 2);
                palette[3] = Rgba{0, 0, 0, 0};
            }
            for (auto &pixel : out)
            {
                pixel = palette[bits & 3];
                bits >>= 2;
            }
        }

        // альфа DXT5 → 16 значений
        inline void alphaBlockDxt5(FileReader &r, std::array<unsigned char, 16> &out)
        {
            const unsigned a0 = r.read_le<std::uint8_t>();
            const unsigned a1 = r.read_le<std::uint8_t>();
            std::uint64_t bits = 0;
            for (int i = 0; i < 6; ++i)
                bits |= std::uint64_t{r.read_le<std::uint8_t>()} << (8 * i);

            std::array<unsigned char, 8> palette{};
            palette[0] = static_cast<unsigned char>(a0);
            palette[1] = static_cast<unsigned char>(a1);
            if (a0 > a1)
                for (unsigned i = 1; i < 7; ++i)
                    palette[i + 1] = static_cast<unsigned char>(((7 - i) * a0 + i * a1) / 7);
            else
            {
                for (unsigned i = 1; i < 5; ++i)
                    palette[i + 1] = static_cast<unsigned char>(((5 - i) * a0 + i * a1) / 5);
                palette[6] = 0;
                palette[7] = 255;
            }
            for (auto &alpha : out)
            {
                alpha = palette[bits & 7];
                bits >>= 3;
            }
        }

        // альфа DXT3 → 16 значений
        inline void alphaBlockDxt3(FileReader &r, std::array<unsigned char, 16> &out)
        {
            auto bits = r.read_le<std::uint64_t>();
            for (auto &alpha : out)
            {
                alpha = static_cast<unsigned char>((bits & 15) * 17);
                bits >>= 4;
            }
        }
    } // namespace dds_detail

    [[nodiscard]] inline Image decodeDds(std::span<const unsigned char> bytes)
    {
        FileReader r{bytes};
        const DdsHeader header{r};
        if (header.width == 0 || header.height == 0 || header.width > 16384 || header.height > 16384)
            throw std::runtime_error("DDS: размер " + std::to_string(header.width) + "×" + std::to_string(header.height));

        Image image;
        image.width = header.width;
        image.height = header.height;
        image.rgba.resize(std::size_t{header.width} * header.height * 4);
        const auto pixelAt = [&](std::uint32_t x, std::uint32_t y) {
            return image.rgba.data() + (std::size_t{y} * header.width + x) * 4;
        };

        if (header.compressed())
        {
            const bool dxt1 = header.fourCC == "DXT1", dxt3 = header.fourCC == "DXT3", dxt5 = header.fourCC == "DXT5";
            if (!dxt1 && !dxt3 && !dxt5)
                throw std::runtime_error("DDS: формат " + header.fourCC + " не поддержан");

            std::array<dds_detail::Rgba, 16> colors{};
            std::array<unsigned char, 16> alphas{};
            for (std::uint32_t by = 0; by < header.height; by += 4)
                for (std::uint32_t bx = 0; bx < header.width; bx += 4)
                {
                    if (dxt5)
                        dds_detail::alphaBlockDxt5(r, alphas);
                    else if (dxt3)
                        dds_detail::alphaBlockDxt3(r, alphas);
                    dds_detail::colorBlock(r, dxt1, colors);

                    for (std::uint32_t i = 0; i < 16; ++i)
                    {
                        const auto x = bx + (i & 3), y = by + (i >> 2);
                        if (x >= header.width || y >= header.height)
                            continue;
                        auto pixel = colors[i];
                        if (!dxt1)
                            pixel[3] = alphas[i];
                        image.hasAlpha |= pixel[3] != 255;
                        std::copy(pixel.begin(), pixel.end(), pixelAt(x, y));
                    }
                }
            return image;
        }

        // несжатая: каналы лежат по маскам
        if (header.bitCount != 32 && header.bitCount != 24)
            throw std::runtime_error("DDS: несжатая текстура, " + std::to_string(header.bitCount) + " бит на пиксель");
        std::array<int, 4> shifts{};
        for (int c = 0; c < 4; ++c)
        {
            if (header.masks[c] != 0 && header.masks[c] >> std::countr_zero(header.masks[c]) != 0xFF)
                throw std::runtime_error("DDS: канал несжатой текстуры не 8 бит");
            shifts[c] = header.masks[c] ? std::countr_zero(header.masks[c]) : -1;
        }
        const std::size_t bytesPerPixel = header.bitCount / 8;
        for (std::uint32_t y = 0; y < header.height; ++y)
            for (std::uint32_t x = 0; x < header.width; ++x)
            {
                std::uint32_t value = 0;
                const auto raw = r.next(bytesPerPixel);
                for (std::size_t i = 0; i < bytesPerPixel; ++i)
                    value |= std::uint32_t{raw[i]} << (8 * i);
                auto *pixel = pixelAt(x, y);
                for (int c = 0; c < 4; ++c)
                    pixel[c] = shifts[c] < 0 ? 255 : static_cast<unsigned char>(value >> shifts[c]);
                image.hasAlpha |= pixel[3] != 255;
            }
        return image;
    }
} // namespace texture
