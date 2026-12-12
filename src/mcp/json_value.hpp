#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mcp
{
    // Значение JSON, разобранное из текста запроса.
    //
    //   const auto request = mcp::parseJson(R"({"method":"tools/call","params":{"name":"search"}})");
    //   request["params"]["name"].text      // "search"
    //   request["нет такого"].isNull()      // true — отсутствующее поле ведёт себя как null
    struct JsonValue
    {
        enum class Kind : std::uint8_t
        {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object,
        };

        Kind kind = Kind::Null;
        bool boolean = false;
        double number = 0;
        std::string text;                                       // для String
        std::string raw;                                        // число как записано: id запроса возвращаем без изменений
        std::vector<JsonValue> items;                           // для Array
        std::vector<std::pair<std::string, JsonValue>> members; // для Object, в порядке записи

        [[nodiscard]] bool isNull() const noexcept { return kind == Kind::Null; }
        [[nodiscard]] bool isString() const noexcept { return kind == Kind::String; }

        // поле объекта; у не-объекта и для отсутствующего поля — общий null
        [[nodiscard]] const JsonValue &operator[](std::string_view key) const noexcept
        {
            for (const auto &[name, value] : members)
                if (name == key)
                    return value;
            static const JsonValue kNull;
            return kNull;
        }

        // строка поля или запасное значение
        [[nodiscard]] std::string string(std::string_view key, std::string_view fallback = {}) const
        {
            const auto &value = (*this)[key];
            return value.isString() ? value.text : std::string(fallback);
        }

        // логическое поле или запасное значение
        [[nodiscard]] bool flag(std::string_view key, bool fallback = false) const noexcept
        {
            const auto &value = (*this)[key];
            return value.kind == Kind::Bool ? value.boolean : fallback;
        }

        // целое поле или запасное значение
        [[nodiscard]] long integer(std::string_view key, long fallback) const noexcept
        {
            const auto &value = (*this)[key];
            return value.kind == Kind::Number ? static_cast<long>(value.number) : fallback;
        }
    };
} // namespace mcp
