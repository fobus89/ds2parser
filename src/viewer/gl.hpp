#pragma once

// OpenGL для вьювера: функции загружает glad (заголовок из поставки GLFW),
// поэтому GLFW просим не подключать системные заголовки OpenGL.
#include <glad/gl.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace viewer
{
    // Сжатые форматы текстур S3TC (расширение GL_EXT_texture_compression_s3tc).
    // DDS из игры хранят пиксели именно так, поэтому их можно отдать видеокарте как есть.
    inline constexpr GLenum kCompressedDxt1 = 0x83F1; // GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
    inline constexpr GLenum kCompressedDxt3 = 0x83F2; // GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
    inline constexpr GLenum kCompressedDxt5 = 0x83F3; // GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
} // namespace viewer
