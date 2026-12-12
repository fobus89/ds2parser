#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include "dds_decoder.hpp"
#include "dds_header.hpp"
#include "file_reader.hpp"
#include "gl.hpp"
#include "image.hpp"

namespace viewer
{
    // Текстура на видеокарте, созданная из ресурса DDS (или из готовой картинки RGBA).
    //
    // Если драйвер понимает S3TC (compressed = true), блоки DXT уходят на видеокарту как есть,
    // вместе со всеми уменьшенными копиями из файла: ничего не распаковывается и не пересчитывается.
    // Иначе берётся самый большой уровень, распаковывается в RGBA, а уменьшенные копии строит драйвер.
    class GpuTexture
    {
    public:
        GpuTexture(std::span<const unsigned char> dds, bool compressed)
        {
            FileReader r{dds};
            const texture::DdsHeader header{r};
            if (header.caps[1] & 0x200)
                throw std::runtime_error("DDS: кубическая карта, во вьювере не показывается");
            width_ = header.width;
            height_ = header.height;
            format_ = header.compressed() ? header.fourCC : "RGBA";

            glGenTextures(1, &id_);
            glBindTexture(GL_TEXTURE_2D, id_);
            try
            {
                if (compressed && header.compressed())
                    uploadCompressed(r, header);
                else
                    uploadDecoded(dds);
            }
            catch (...)
            {
                glDeleteTextures(1, &id_);
                throw;
            }
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        // из готовой картинки RGBA (улучшенная текстура); уменьшенные копии строит драйвер
        explicit GpuTexture(const texture::Image &image) : width_{image.width}, height_{image.height}, format_{"RGBA"}
        {
            glGenTextures(1, &id_);
            glBindTexture(GL_TEXTURE_2D, id_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(image.width), static_cast<GLsizei>(image.height),
                         0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        ~GpuTexture() { glDeleteTextures(1, &id_); }
        GpuTexture(GpuTexture &&other) noexcept { *this = std::move(other); }
        GpuTexture &operator=(GpuTexture &&other) noexcept
        {
            std::swap(id_, other.id_);
            std::swap(width_, other.width_);
            std::swap(height_, other.height_);
            std::swap(format_, other.format_);
            return *this;
        }

        [[nodiscard]] GLuint id() const noexcept { return id_; }
        [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
        [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
        [[nodiscard]] const std::string &format() const noexcept { return format_; } // "DXT1", "DXT5", "RGBA"

    private:
        void uploadCompressed(FileReader &r, const texture::DdsHeader &header)
        {
            const bool dxt1 = header.fourCC == "DXT1";
            const GLenum format = dxt1 ? kCompressedDxt1 : header.fourCC == "DXT3" ? kCompressedDxt3 : kCompressedDxt5;
            if (!dxt1 && header.fourCC != "DXT3" && header.fourCC != "DXT5")
                throw std::runtime_error("DDS: формат " + header.fourCC + " не поддержан");

            const std::size_t blockBytes = dxt1 ? 8 : 16;
            const auto levels = (std::max)(header.mipCount, std::uint32_t{1});
            auto width = header.width, height = header.height;
            std::uint32_t uploaded = 0;
            for (; uploaded < levels; ++uploaded)
            {
                const std::size_t size = std::size_t{(width + 3) / 4} * ((height + 3) / 4) * blockBytes;
                if (size > r.remaining())
                    break; // файл короче, чем обещает заголовок: берём уровни, которые есть
                glCompressedTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(uploaded), format, static_cast<GLsizei>(width),
                                       static_cast<GLsizei>(height), 0, static_cast<GLsizei>(size), r.next(size).data());
                width = (std::max)(width / 2, std::uint32_t{1});
                height = (std::max)(height / 2, std::uint32_t{1});
            }
            if (uploaded == 0)
                throw std::runtime_error("DDS: в файле нет ни одного уровня целиком");
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(uploaded - 1));
        }

        void uploadDecoded(std::span<const unsigned char> dds)
        {
            const auto image = texture::decodeDds(dds);
            format_ = "RGBA";
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(image.width), static_cast<GLsizei>(image.height),
                         0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
        }

        GLuint id_ = 0;
        std::uint32_t width_ = 0;
        std::uint32_t height_ = 0;
        std::string format_;
    };
} // namespace viewer
