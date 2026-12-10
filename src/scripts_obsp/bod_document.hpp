#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "bod_header.hpp"
#include "bod_value.hpp"
#include "file_reader.hpp"

namespace obsp::bod
{
// Ссылка на другую запись вместе с тем, где она встретилась ("Класс.Свойство").
struct FoundRef
{
    NativeRef ref;
    std::string where;
};

// Разобранный BOD-объект: блок данных записи или описание внутри объявления класса.
//
// Грамматика (после 16-байтового BodHeader):
//   объект  = u8 encoding: 0 → u32 id ссылки на объект; 1/4 → [u32 nativeTypeId при 4],
//             символ имени класса, u32 число свойств, свойства (символ ключа + значение)
//   символ  = u8: 0 → u32 индекс уже прочитанного символа; 1 → u64 hash, u16 длина, текст
//   значение = u8 Tag и данные (см. bod_value.hpp)
struct Document
{
    std::optional<BodHeader> header; // нет у описания внутри класса
    Value root;
    std::vector<Symbol> symbols;
    std::unordered_map<std::uint32_t, std::shared_ptr<const Object>> objects;
    std::vector<FoundRef> refs; // все NativeRef в порядке появления

    // объект корня или значения: записанный целиком или по id
    [[nodiscard]] const Object *resolve(const Value &v) const
    {
        if (v.object)
            return v.object.get();
        if (v.objectId)
            if (const auto it = objects.find(*v.objectId); it != objects.end())
                return it->second.get();
        return nullptr;
    }

    [[nodiscard]] const Object *rootObject() const { return resolve(root); }

    // Целый блок данных записи: заголовок BOD и корневой объект до конца блока.
    static Document parse(FileReader &r)
    {
        Document doc;
        doc.header.emplace(r);
        Parser{r, doc}.parseRoot();
        if (!r.eof())
            throw std::runtime_error("BOD: после корневого объекта осталось " + std::to_string(r.remaining()) +
                                     " байт");
        return doc;
    }

    // Объект без заголовка, с уже известными символами (описание внутри класса).
    static Document parseInline(FileReader &r, std::span<const Symbol> knownSymbols)
    {
        Document doc;
        doc.symbols.assign(knownSymbols.begin(), knownSymbols.end());
        Parser{r, doc}.parseRoot();
        return doc;
    }

private:
    class Parser
    {
    public:
        Parser(FileReader &r, Document &doc) : r_(r), doc_(doc) {}

        void parseRoot() { doc_.root = object(Object::kRootId, 0); }

    private:
        static constexpr std::size_t kMaxDepth = 256;

        [[noreturn]] void fail(const std::string &what) const
        {
            throw std::runtime_error("BOD: " + what + " (позиция " + std::to_string(r_.tell()) + ")");
        }

        Symbol symbol()
        {
            const auto flag = r_.read_le<std::uint8_t>();
            if (flag == 0)
            {
                const auto index = r_.read_le<std::uint32_t>();
                if (index >= doc_.symbols.size())
                    fail("ссылка на несуществующий символ " + std::to_string(index));
                return doc_.symbols[index];
            }
            if (flag != 1)
                fail("неизвестная запись символа " + std::to_string(flag));

            Symbol s;
            s.hash = r_.read_le<std::uint64_t>();
            s.name = r_.next_string(r_.read_le<std::uint16_t>());
            doc_.symbols.push_back(s);
            return s;
        }

        NativeRef nativeRef()
        {
            NativeRef ref;
            ref.packageId = r_.read_le<std::uint32_t>();
            ref.resourceHash = r_.read_le<std::uint64_t>();
            return ref;
        }

        Value object(std::uint32_t id, std::size_t depth)
        {
            if (depth > kMaxDepth)
                fail("слишком глубокая вложенность");

            Value v;
            v.tag = Tag::Object;
            const auto encoding = r_.read_le<std::uint8_t>();
            if (encoding == 0)
            {
                v.objectId = r_.read_le<std::uint32_t>();
                return v;
            }
            if (encoding != 1 && encoding != 4)
                fail("неизвестная кодировка объекта " + std::to_string(encoding));
            if (doc_.objects.contains(id))
                fail("повторный id объекта " + std::to_string(id));

            auto o = std::make_shared<Object>();
            o->id = id;
            o->encoding = encoding;
            if (encoding == 4)
                o->nativeTypeId = r_.read_le<std::uint32_t>();
            o->className = symbol();
            doc_.objects.emplace(id, o); // регистрируем до свойств: на него могут сослаться изнутри

            const auto count = r_.read_le<std::uint32_t>();
            if (count > r_.remaining())
                fail("число свойств " + std::to_string(count) + " больше остатка блока");
            o->properties.reserve(count);
            for (std::uint32_t i = 0; i < count; ++i)
            {
                Property p;
                p.key = symbol();
                p.value = value(depth + 1, o->className.name + "." + p.key.name);
                o->properties.push_back(std::move(p));
            }
            v.object = std::move(o);
            return v;
        }

        void items(Value &v, std::uint32_t count, std::size_t depth, const std::string &where)
        {
            const std::uint64_t total = std::uint64_t{count} * (v.isMap ? 2 : 1);
            if (total > r_.remaining())
                fail("число элементов " + std::to_string(total) + " больше остатка блока");
            v.items.reserve(total);
            for (std::uint64_t i = 0; i < total; ++i)
                v.items.push_back(value(depth + 1, where));
        }

        Value value(std::size_t depth, const std::string &where)
        {
            if (depth > kMaxDepth)
                fail("слишком глубокая вложенность");

            const auto tag = static_cast<Tag>(r_.read_le<std::uint8_t>());
            Value v;
            v.tag = tag;
            switch (tag)
            {
            case Tag::U32:
                v.integer = r_.read_le<std::uint32_t>();
                break;
            case Tag::F32:
                v.number = r_.read_le<float>();
                break;
            case Tag::U8:
                v.integer = r_.read_le<std::uint8_t>();
                break;
            case Tag::String:
                if (r_.read_le<std::uint8_t>() != 0xFF)
                    fail("у строки нет маркера FF");
                v.text = r_.next_string(r_.read_le<std::uint16_t>());
                break;
            case Tag::Symbol:
                v.text = symbol().name;
                break;
            case Tag::Object:
            {
                const auto id = r_.read_le<std::uint32_t>();
                v = object(id, depth + 1);
                break;
            }
            case Tag::Array:
            {
                const auto count = r_.read_le<std::uint32_t>();
                const auto flags = r_.read_le<std::uint8_t>();
                if (flags > 1)
                    fail("неизвестные флаги массива " + std::to_string(flags));
                v.isMap = flags == 1;
                items(v, count, depth, where);
                break;
            }
            case Tag::List:
                items(v, r_.read_le<std::uint32_t>(), depth, where);
                break;
            case Tag::TypedMap:
            {
                const auto next = r_.peek(r_.remaining() >= 2 ? 2 : r_.remaining());
                if (next.size() == 2 && next[0] == 0x07 && next[1] == 0xFC)
                {
                    r_.skip(2);
                    v.ref = nativeRef();
                    doc_.refs.push_back({*v.ref, where});
                    break;
                }
                const auto count = r_.read_le<std::uint32_t>();
                if (r_.read_le<std::uint8_t>() != 1)
                    fail("неизвестные флаги typed map");
                v.isMap = true;
                items(v, count, depth, where);
                break;
            }
            case Tag::NativeRef:
                v.ref = nativeRef();
                doc_.refs.push_back({*v.ref, where});
                break;
            case Tag::Null:
                break;
            case Tag::ObjectRef:
                v.objectId = r_.read_le<std::uint32_t>();
                if (!doc_.objects.contains(*v.objectId))
                    fail("ссылка на ещё не прочитанный объект " + std::to_string(*v.objectId));
                break;
            default:
                fail("неизвестный тег значения " + std::to_string(static_cast<int>(tag)));
            }
            return v;
        }

        FileReader &r_;
        Document &doc_;
    };
};
} // namespace obsp::bod
