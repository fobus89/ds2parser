#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "bod_document.hpp"
#include "bod_value.hpp"
#include "file_reader.hpp"

namespace obsp
{
// 4а. ДАННЫЕ записи с kind == ClassDeclaration.
// Смещение   Поле           Значение                          Размер поля
// +0..3      version        1                                    4 байта
// +4..7      symbolCount                                         4 байта
// +8..11     maxNameLength                                       4 байта
// +12...     symbolCount имён: u64 hash, u32 длина, текст   (локальная таблица имён класса)
// затем:
// +0..7      fullHash       = RecordEntry::fullHash             8 байт
// +8..11     packageId      = RecordEntry::packageId            4 байта
// +12..19    resourceHash   = RecordEntry::resourceHash         8 байт
// +20..27    parentHash     хеш имени родительского класса      8 байт (имя есть в таблице имён)
// +28..31    propertyCount                                       4 байта
// +32...     свойства: u64 хеш имени (из таблицы имён) + значение.
//
// Свойство Description бывает двух видов:
//   0A 07 FC + u32 packageId + u64 resourceHash  — ссылка на запись-описание (BOD)
//   0A 07 + u32 + 00 + объект BOD                — описание прямо внутри класса,
//                                                 символы объекта — по индексам таблицы имён.
// До Description могут идти простые значения (u32, float, u8, ссылка) — их пропускаем.
// Всё остальное — байткод класса, его не разбираем: тогда description = Unreadable.
struct ClassDeclaration
{
    enum class DescriptionKind
    {
        None,       // свойства Description нет — смотри родителя
        Reference,  // descriptionRef
        Inline,     // inlineDescription
        Unreadable, // перед Description идёт байткод, который мы не разбираем
    };

    std::uint32_t version = 0;
    std::uint32_t maxNameLength = 0;
    std::vector<bod::Symbol> symbols; // локальная таблица имён, по порядку

    std::uint64_t fullHash = 0;
    std::uint32_t packageId = 0;
    std::uint64_t resourceHash = 0;
    std::uint64_t parentHash = 0;
    std::string parentName; // полное имя родителя ("пакет/класс") или имя встроенного класса движка
    std::uint32_t propertyCount = 0;

    DescriptionKind descriptionKind = DescriptionKind::None;
    std::optional<bod::NativeRef> descriptionRef;
    std::optional<bod::Document> inlineDescription;

    explicit ClassDeclaration(FileReader &r)
    {
        version = r.read_le<std::uint32_t>();
        if (version != 1)
            throw std::runtime_error("OBSP: неизвестная версия класса " + std::to_string(version));

        const auto symbolCount = r.read_le<std::uint32_t>();
        maxNameLength = r.read_le<std::uint32_t>();
        symbols.reserve(symbolCount);
        for (std::uint32_t i = 0; i < symbolCount; ++i)
        {
            bod::Symbol s;
            s.hash = r.read_le<std::uint64_t>();
            const auto len = r.read_le<std::uint32_t>();
            if (len > maxNameLength)
                throw std::runtime_error("OBSP: имя в классе длиннее maxNameLength");
            s.name = r.next_string(len);
            symbols.push_back(std::move(s));
        }

        fullHash = r.read_le<std::uint64_t>();
        packageId = r.read_le<std::uint32_t>();
        resourceHash = r.read_le<std::uint64_t>();
        parentHash = r.read_le<std::uint64_t>();
        if (const auto *parent = symbolName(parentHash))
            parentName = *parent;
        propertyCount = r.read_le<std::uint32_t>();

        readDescription(r);
    }

    [[nodiscard]] const std::string *symbolName(std::uint64_t hash) const noexcept
    {
        for (const auto &s : symbols)
            if (s.hash == hash)
                return &s.name;
        return nullptr;
    }

private:
    static bool nextIsNativeRef(FileReader &r)
    {
        const auto next = r.peek(r.remaining() >= 2 ? 2 : r.remaining());
        return next.size() == 2 && next[0] == 0x07 && next[1] == 0xFC;
    }

    void readDescription(FileReader &r)
    {
        for (std::uint32_t i = 0; i < propertyCount; ++i)
        {
            const auto key = r.read_le<std::uint64_t>();
            const auto *name = symbolName(key);
            const auto tag = static_cast<bod::Tag>(r.read_le<std::uint8_t>());

            if (name && *name == "Description" && tag == bod::Tag::TypedMap)
            {
                if (nextIsNativeRef(r))
                {
                    r.skip(2);
                    bod::NativeRef ref;
                    ref.packageId = r.read_le<std::uint32_t>();
                    ref.resourceHash = r.read_le<std::uint64_t>();
                    descriptionRef = ref;
                    descriptionKind = DescriptionKind::Reference;
                    return;
                }
                if (r.read_le<std::uint8_t>() != 0x07)
                    return unreadable();
                r.skip(4);
                if (r.read_le<std::uint8_t>() != 0)
                    return unreadable();
                inlineDescription = bod::Document::parseInline(r, symbols);
                descriptionKind = DescriptionKind::Inline;
                return;
            }

            // простые значения до Description пропускаем
            if (tag == bod::Tag::U32 || tag == bod::Tag::F32)
                r.skip(4);
            else if (tag == bod::Tag::U8)
                r.skip(1);
            else if (tag == bod::Tag::TypedMap && nextIsNativeRef(r))
                r.skip(2 + 4 + 8);
            else
                return unreadable(); // дальше байткод класса
        }
        descriptionKind = DescriptionKind::None; // Description нет — описание у родителя
    }

    void unreadable() { descriptionKind = DescriptionKind::Unreadable; }
};
} // namespace obsp
