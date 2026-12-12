#pragma once

#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

#include "json_value.hpp"

namespace mcp
{
    // Разбор текста JSON в JsonValue. Понимает весь JSON, который присылает клиент MCP;
    // \uXXXX переводится в UTF-8 (суррогатные пары — тоже).
    class JsonParser
    {
    public:
        explicit JsonParser(std::string_view text) : text_{text} {}

        [[nodiscard]] JsonValue parse()
        {
            auto value = this->value(0);
            skipSpace();
            if (at_ != text_.size())
                fail("после значения остался текст");
            return value;
        }

    private:
        static constexpr std::size_t kMaxDepth = 64;

        [[noreturn]] void fail(const char *what) const
        {
            throw std::runtime_error("JSON: " + std::string(what) + " (позиция " + std::to_string(at_) + ")");
        }

        void skipSpace() noexcept
        {
            while (at_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[at_])))
                ++at_;
        }

        [[nodiscard]] char peek() const { return at_ < text_.size() ? text_[at_] : '\0'; }

        void expect(std::string_view word)
        {
            if (text_.substr(at_, word.size()) != word)
                fail("неизвестное слово");
            at_ += word.size();
        }

        JsonValue value(std::size_t depth)
        {
            if (depth > kMaxDepth)
                fail("слишком глубокая вложенность");
            skipSpace();
            JsonValue out;
            switch (peek())
            {
            case '{':
                out.kind = JsonValue::Kind::Object;
                for (++at_, skipSpace(); peek() != '}';)
                {
                    skipSpace();
                    auto key = string();
                    skipSpace();
                    if (peek() != ':')
                        fail("после имени поля нет двоеточия");
                    ++at_;
                    out.members.emplace_back(std::move(key), value(depth + 1));
                    skipSpace();
                    if (peek() == ',')
                        ++at_;
                    else if (peek() != '}')
                        fail("в объекте нет запятой или закрывающей скобки");
                }
                ++at_;
                return out;
            case '[':
                out.kind = JsonValue::Kind::Array;
                for (++at_, skipSpace(); peek() != ']';)
                {
                    out.items.push_back(value(depth + 1));
                    skipSpace();
                    if (peek() == ',')
                        ++at_;
                    else if (peek() != ']')
                        fail("в массиве нет запятой или закрывающей скобки");
                }
                ++at_;
                return out;
            case '"':
                out.kind = JsonValue::Kind::String;
                out.text = string();
                return out;
            case 't':
                expect("true");
                out.kind = JsonValue::Kind::Bool;
                out.boolean = true;
                return out;
            case 'f':
                expect("false");
                out.kind = JsonValue::Kind::Bool;
                return out;
            case 'n':
                expect("null");
                return out;
            default:
                return number();
            }
        }

        JsonValue number()
        {
            const auto begin = at_;
            while (at_ < text_.size() && (std::isdigit(static_cast<unsigned char>(text_[at_])) || text_[at_] == '-' ||
                                          text_[at_] == '+' || text_[at_] == '.' || text_[at_] == 'e' || text_[at_] == 'E'))
                ++at_;
            JsonValue out;
            out.kind = JsonValue::Kind::Number;
            out.raw = text_.substr(begin, at_ - begin);
            char *end = nullptr; // strtod, а не from_chars: для дробных чисел его нет в libc++ на Маке
            out.number = std::strtod(out.raw.c_str(), &end);
            if (out.raw.empty() || end != out.raw.c_str() + out.raw.size())
                fail("ожидалось значение");
            return out;
        }

        // четыре шестнадцатеричные цифры после \u
        unsigned hex4()
        {
            if (at_ + 4 > text_.size())
                fail("оборванная запись \\u");
            unsigned code = 0;
            const auto result = std::from_chars(text_.data() + at_, text_.data() + at_ + 4, code, 16);
            if (result.ptr != text_.data() + at_ + 4)
                fail("в записи \\u не шестнадцатеричные цифры");
            at_ += 4;
            return code;
        }

        static void appendUtf8(std::string &out, unsigned code)
        {
            if (code < 0x80)
                out += static_cast<char>(code);
            else if (code < 0x800)
                out += {static_cast<char>(0xC0 | (code >> 6)), static_cast<char>(0x80 | (code & 0x3F))};
            else if (code < 0x10000)
                out += {static_cast<char>(0xE0 | (code >> 12)), static_cast<char>(0x80 | ((code >> 6) & 0x3F)),
                        static_cast<char>(0x80 | (code & 0x3F))};
            else
                out += {static_cast<char>(0xF0 | (code >> 18)), static_cast<char>(0x80 | ((code >> 12) & 0x3F)),
                        static_cast<char>(0x80 | ((code >> 6) & 0x3F)), static_cast<char>(0x80 | (code & 0x3F))};
        }

        std::string string()
        {
            if (peek() != '"')
                fail("ожидалась строка");
            std::string out;
            for (++at_; at_ < text_.size() && text_[at_] != '"'; ++at_)
            {
                if (text_[at_] != '\\')
                {
                    out += text_[at_];
                    continue;
                }
                if (++at_ >= text_.size())
                    break;
                switch (text_[at_])
                {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':
                {
                    ++at_;
                    unsigned code = hex4();
                    if (code >= 0xD800 && code < 0xDC00 && text_.substr(at_, 2) == "\\u") // первая половина пары
                    {
                        at_ += 2;
                        code = 0x10000 + ((code - 0xD800) << 10) + (hex4() - 0xDC00);
                    }
                    appendUtf8(out, code);
                    --at_; // цикл сам шагнёт на следующий символ
                    break;
                }
                default: out += text_[at_]; // \" \\ \/
                }
            }
            if (peek() != '"')
                fail("строка не закрыта");
            ++at_;
            return out;
        }

        std::string_view text_;
        std::size_t at_ = 0;
    };

    [[nodiscard]] inline JsonValue parseJson(std::string_view text) { return JsonParser{text}.parse(); }
} // namespace mcp
