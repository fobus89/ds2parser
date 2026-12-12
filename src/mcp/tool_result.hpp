#pragma once

#include <string>

namespace mcp
{
    // Ответ инструмента: текст (обычно JSON) и, если есть, картинка для показа.
    struct ToolResult
    {
        std::string text;
        std::string imagePng; // PNG в Base64; пусто — картинки нет
        bool isError = false;
    };
} // namespace mcp
