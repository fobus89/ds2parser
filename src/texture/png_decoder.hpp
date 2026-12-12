#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <zlib.h>

#include "file_reader.hpp"
#include "image.hpp"

namespace texture
{
    // Чтение PNG в RGBA. Нужно, чтобы забрать картинки, которые вернул апскейлер (Real-ESRGAN),
    // и читает ровно то, что он пишет: 8 бит на канал, RGB или RGBA, без чересстрочности.
    // Палитра, оттенки серого, 16 бит и чересстрочность — исключение с понятным текстом.
    //
    // Файл PNG (все числа big-endian):
    // Смещение   Поле        Значение                  Размер
    // +0..7      подпись     89 "PNG" 0D 0A 1A 0A      8 байт
    // дальше — блоки подряд до IEND:
    //   length   сколько байт данных                   4 байта
    //   type     "IHDR", "IDAT", "IEND", ...           4 байта
    //   data                                           length байт
    //   crc      CRC-32 от type и data                 4 байта
    //
    // IHDR (13 байт, всегда первый):
    // +0..3      width                                 4 байта
    // +4..7      height                                4 байта
    // +8         bitDepth    8                         1 байт
    // +9         colorType   2 — RGB, 6 — RGBA         1 байт
    // +10        compression 0 (zlib)                  1 байт
    // +11        filter      0                         1 байт
    // +12        interlace   0 — нет                   1 байт
    //
    // IDAT: данные всех блоков IDAT подряд — один поток zlib. Внутри строки сверху вниз,
    // перед каждой строкой байт фильтра; байт пикселя записан как разность с предсказанием:
    //   0 None     — как есть
    //   1 Sub      — минус пиксель слева
    //   2 Up       — минус пиксель сверху
    //   3 Average  — минус среднее левого и верхнего
    //   4 Paeth    — минус тот из левого, верхнего и левого-верхнего, что ближе к left + up - upLeft
    // Остальные блоки (gAMA, pHYs, tEXt...) на пиксели не влияют и пропускаются.
    namespace png_detail
    {
        inline constexpr std::string_view kSignature{"\x89PNG\r\n\x1A\n", 8};
        inline constexpr std::uint32_t kMaxSide = 16384; // защита от мусора в заголовке

        [[nodiscard]] constexpr unsigned char paeth(int left, int up, int upLeft) noexcept
        {
            const int estimate = left + up - upLeft;
            const int toLeft = std::abs(estimate - left), toUp = std::abs(estimate - up),
                      toUpLeft = std::abs(estimate - upLeft);
            if (toLeft <= toUp && toLeft <= toUpLeft)
                return static_cast<unsigned char>(left);
            return static_cast<unsigned char>(toUp <= toUpLeft ? up : upLeft);
        }

        // Снять фильтр со строки на месте. row и previous — байты пикселей без байта фильтра;
        // previous — уже восстановленная строка выше (у первой строки пустая: сверху нули).
        inline void unfilter(unsigned filter, std::span<unsigned char> row, std::span<const unsigned char> previous,
                             std::size_t pixelBytes)
        {
            const auto left = [&](std::size_t i) -> int { return i >= pixelBytes ? row[i - pixelBytes] : 0; };
            const auto up = [&](std::size_t i) -> int { return previous.empty() ? 0 : previous[i]; };
            const auto upLeft = [&](std::size_t i) -> int {
                return previous.empty() || i < pixelBytes ? 0 : previous[i - pixelBytes];
            };
            switch (filter)
            {
            case 0:
                return;
            case 1:
                for (std::size_t i = pixelBytes; i < row.size(); ++i)
                    row[i] = static_cast<unsigned char>(row[i] + row[i - pixelBytes]);
                return;
            case 2:
                for (std::size_t i = 0; i < row.size() && !previous.empty(); ++i)
                    row[i] = static_cast<unsigned char>(row[i] + previous[i]);
                return;
            case 3:
                for (std::size_t i = 0; i < row.size(); ++i)
                    row[i] = static_cast<unsigned char>(row[i] + (left(i) + up(i)) / 2);
                return;
            case 4:
                for (std::size_t i = 0; i < row.size(); ++i)
                    row[i] = static_cast<unsigned char>(row[i] + paeth(left(i), up(i), upLeft(i)));
                return;
            default:
                throw std::runtime_error("PNG: неизвестный фильтр строки " + std::to_string(filter));
            }
        }

        // Поток zlib, который приходит кусками (блоки IDAT) и распаковывается в один буфер.
        class Inflater
        {
        public:
            explicit Inflater(std::span<unsigned char> out)
            {
                if (inflateInit(&stream_) != Z_OK)
                    throw std::runtime_error("PNG: zlib не запустился");
                stream_.next_out = out.data();
                stream_.avail_out = static_cast<uInt>(out.size());
            }

            ~Inflater() { inflateEnd(&stream_); }

            Inflater(const Inflater &) = delete;
            Inflater &operator=(const Inflater &) = delete;

            void feed(std::span<const unsigned char> in)
            {
                if (in.empty() || finished_)
                    return;
                stream_.next_in = const_cast<Bytef *>(in.data()); // zlib не меняет вход
                stream_.avail_in = static_cast<uInt>(in.size());
                step();
                if (stream_.avail_in != 0 && !finished_)
                {
                    // буфер полон, а поток не кончился: остаться должен только хвост zlib без пикселей
                    unsigned char spare = 0;
                    stream_.next_out = &spare;
                    stream_.avail_out = 1;
                    step();
                    if (stream_.avail_out == 0)
                        throw std::runtime_error("PNG: пикселей в файле больше, чем обещает заголовок");
                    stream_.next_out = nullptr;
                    stream_.avail_out = 0;
                }
            }

            [[nodiscard]] bool full() const noexcept { return stream_.avail_out == 0; }

        private:
            void step()
            {
                const int code = inflate(&stream_, Z_NO_FLUSH);
                if (code == Z_STREAM_END)
                    finished_ = true;
                else if (code != Z_OK && code != Z_BUF_ERROR)
                    throw std::runtime_error("PNG: zlib не распаковал строки (код " + std::to_string(code) + ")");
            }

            z_stream stream_{};
            bool finished_ = false;
        };
    } // namespace png_detail

    [[nodiscard]] inline Image decodePng(std::span<const unsigned char> bytes)
    {
        FileReader r{bytes};
        if (r.remaining() < png_detail::kSignature.size() ||
            r.next_string(png_detail::kSignature.size()) != png_detail::kSignature)
            throw std::runtime_error("PNG: неверная подпись");

        Image image;
        std::size_t channels = 0;
        std::vector<unsigned char> rows; // строки как в файле: байт фильтра + пиксели
        std::optional<png_detail::Inflater> inflater;
        bool ended = false;

        while (!ended)
        {
            if (r.remaining() < 12)
                throw std::runtime_error("PNG: файл обрывается, блока IEND нет");
            const auto length = r.read_be<std::uint32_t>();
            if (r.remaining() < std::size_t{length} + 8)
                throw std::runtime_error("PNG: файл обрывается посреди блока");
            const auto typeAndData = r.peek(4 + std::size_t{length});
            const auto type = r.next_string(4);
            const auto data = r.next(length);
            if (r.read_be<std::uint32_t>() != crc32(0, typeAndData.data(), static_cast<uInt>(typeAndData.size())))
                throw std::runtime_error("PNG: не сошлась контрольная сумма блока " + std::string(type));

            if (type == "IHDR")
            {
                FileReader header{data};
                image.width = header.read_be<std::uint32_t>();
                image.height = header.read_be<std::uint32_t>();
                const auto bitDepth = header.read_be<std::uint8_t>();
                const auto colorType = header.read_be<std::uint8_t>();
                header.skip(2); // compression и filter — всегда 0
                const auto interlace = header.read_be<std::uint8_t>();

                if (image.width == 0 || image.height == 0 || image.width > png_detail::kMaxSide ||
                    image.height > png_detail::kMaxSide)
                    throw std::runtime_error("PNG: странный размер " + std::to_string(image.width) + "×" +
                                             std::to_string(image.height));
                if (bitDepth != 8 || (colorType != 2 && colorType != 6))
                    throw std::runtime_error("PNG: читается только RGB и RGBA по 8 бит, а здесь тип цвета " +
                                             std::to_string(colorType) + ", бит на канал " + std::to_string(bitDepth));
                if (interlace != 0)
                    throw std::runtime_error("PNG: чересстрочные картинки не читаются");

                channels = colorType == 6 ? 4 : 3;
                rows.resize((1 + std::size_t{image.width} * channels) * image.height);
                inflater.emplace(rows);
            }
            else if (type == "IDAT")
            {
                if (!inflater)
                    throw std::runtime_error("PNG: пиксели идут раньше заголовка");
                inflater->feed(data);
            }
            else if (type == "IEND")
                ended = true;
        }
        if (!inflater || !inflater->full())
            throw std::runtime_error("PNG: пикселей в файле меньше, чем обещает заголовок");

        const std::size_t rowBytes = std::size_t{image.width} * channels;
        image.rgba.resize(std::size_t{image.width} * image.height * 4);
        std::span<const unsigned char> previous;
        for (std::uint32_t y = 0; y < image.height; ++y)
        {
            auto *line = rows.data() + (1 + rowBytes) * y;
            const std::span<unsigned char> row{line + 1, rowBytes};
            png_detail::unfilter(line[0], row, previous, channels);
            previous = row;

            auto *out = image.rgba.data() + std::size_t{y} * image.width * 4;
            for (std::uint32_t x = 0; x < image.width; ++x, out += 4)
            {
                const auto *in = row.data() + x * channels;
                out[0] = in[0];
                out[1] = in[1];
                out[2] = in[2];
                out[3] = channels == 4 ? in[3] : 255;
                image.hasAlpha = image.hasAlpha || out[3] != 255;
            }
        }
        return image;
    }
} // namespace texture
