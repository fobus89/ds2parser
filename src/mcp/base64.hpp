#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace mcp
{
    // байты → текст Base64 (так MCP передаёт картинки)
    [[nodiscard]] inline std::string base64(std::span<const unsigned char> bytes)
    {
        static constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((bytes.size() + 2) / 3 * 4);
        for (std::size_t i = 0; i < bytes.size(); i += 3)
        {
            const unsigned a = bytes[i], b = i + 1 < bytes.size() ? bytes[i + 1] : 0, c = i + 2 < bytes.size() ? bytes[i + 2] : 0;
            const unsigned triple = (a << 16) | (b << 8) | c;
            out += kAlphabet[triple >> 18];
            out += kAlphabet[(triple >> 12) & 63];
            out += i + 1 < bytes.size() ? kAlphabet[(triple >> 6) & 63] : '=';
            out += i + 2 < bytes.size() ? kAlphabet[triple & 63] : '=';
        }
        return out;
    }
} // namespace mcp
