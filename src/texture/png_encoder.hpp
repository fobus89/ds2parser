#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

#include <zlib.h>

#include "image.hpp"

namespace texture
{
    // Запись картинки в PNG (8 бит на канал). Без альфы пишется RGB, с альфой — RGBA.
    //
    // PNG: подпись (8 байт), затем блоки: u32 длина, 4 буквы типа, данные, u32 CRC (всё big-endian).
    //   IHDR — размер и формат, IDAT — сжатые zlib строки (перед каждой байт фильтра), IEND — конец.
    // Фильтр строк — 1 (Sub: разность с пикселем слева): считается быстро и заметно помогает сжатию.
    namespace png_detail
    {
        inline void putU32(std::vector<unsigned char> &out, std::uint32_t v)
        {
            for (int shift = 24; shift >= 0; shift -= 8)
                out.push_back(static_cast<unsigned char>(v >> shift));
        }

        inline void chunk(std::vector<unsigned char> &out, const char type[4], std::span<const unsigned char> data)
        {
            putU32(out, static_cast<std::uint32_t>(data.size()));
            const auto start = out.size();
            out.insert(out.end(), type, type + 4);
            out.insert(out.end(), data.begin(), data.end());
            putU32(out, static_cast<std::uint32_t>(crc32(0, out.data() + start, static_cast<uInt>(out.size() - start))));
        }
    } // namespace png_detail

    [[nodiscard]] inline std::vector<unsigned char> encodePng(const Image &image, int zlibLevel = 3)
    {
        if (image.rgba.size() != std::size_t{image.width} * image.height * 4 || image.rgba.empty())
            throw std::invalid_argument("PNG: размер пикселей не совпадает с шириной и высотой");

        const std::size_t channels = image.hasAlpha ? 4 : 3;
        const std::size_t rowBytes = 1 + std::size_t{image.width} * channels;
        std::vector<unsigned char> rows(rowBytes * image.height);
        for (std::uint32_t y = 0; y < image.height; ++y)
        {
            const auto *in = image.rgba.data() + std::size_t{y} * image.width * 4;
            auto *out = rows.data() + rowBytes * y;
            *out++ = 1; // фильтр Sub
            for (std::uint32_t x = 0; x < image.width; ++x)
                for (std::size_t c = 0; c < channels; ++c)
                    *out++ = static_cast<unsigned char>(in[x * 4 + c] - (x ? in[(x - 1) * 4 + c] : 0));
        }

        uLongf packedSize = compressBound(static_cast<uLong>(rows.size()));
        std::vector<unsigned char> packed(packedSize);
        if (compress2(packed.data(), &packedSize, rows.data(), static_cast<uLong>(rows.size()), zlibLevel) != Z_OK)
            throw std::runtime_error("PNG: zlib не смог сжать строки");
        packed.resize(packedSize);

        std::vector<unsigned char> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        std::vector<unsigned char> header;
        png_detail::putU32(header, image.width);
        png_detail::putU32(header, image.height);
        header.push_back(8);                                               // бит на канал
        header.push_back(static_cast<unsigned char>(image.hasAlpha ? 6 : 2)); // 6 — RGBA, 2 — RGB
        header.insert(header.end(), {0, 0, 0});                            // сжатие, фильтр, чересстрочность
        png_detail::chunk(out, "IHDR", header);
        png_detail::chunk(out, "IDAT", packed);
        png_detail::chunk(out, "IEND", {});
        return out;
    }
} // namespace texture
