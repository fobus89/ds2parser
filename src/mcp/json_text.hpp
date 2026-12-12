#pragma once

#include <format>
#include <string>
#include <string_view>

namespace mcp
{
    // строка в кавычках по правилам JSON
    [[nodiscard]] inline std::string quote(std::string_view text)
    {
        std::string out = "\"";
        for (const unsigned char c : text)
            switch (c)
            {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20)
                    out += std::format("\\u{:04x}", c);
                else
                    out += static_cast<char>(c);
            }
        return out + "\"";
    }

    // Собирает текст JSON-объекта поле за полем:
    //   JsonObject{}.add("name", "Death").add("clips", 1040).add("parts", "[1,2]", true).text()
    class JsonObject
    {
    public:
        JsonObject &add(std::string_view key, std::string_view value) { return raw(key, quote(value)); }
        JsonObject &add(std::string_view key, const char *value) { return raw(key, quote(value)); }
        JsonObject &add(std::string_view key, const std::string &value) { return raw(key, quote(value)); }
        JsonObject &add(std::string_view key, bool value) { return raw(key, value ? "true" : "false"); }
        JsonObject &add(std::string_view key, std::size_t value) { return raw(key, std::to_string(value)); }
        JsonObject &add(std::string_view key, double value) { return raw(key, std::format("{:.3f}", value)); }

        // value — готовый текст JSON (массив или объект)
        JsonObject &raw(std::string_view key, std::string_view value)
        {
            text_ += (text_.empty() ? "" : ",") + quote(key) + ":" + std::string(value);
            return *this;
        }

        [[nodiscard]] std::string text() const { return "{" + text_ + "}"; }

    private:
        std::string text_;
    };

    // массив JSON из готовых текстов значений
    template <class Range>
    [[nodiscard]] std::string jsonArray(const Range &values)
    {
        std::string out = "[";
        for (const auto &value : values)
            out += (out.size() > 1 ? "," : "") + std::string(value);
        return out + "]";
    }
} // namespace mcp
