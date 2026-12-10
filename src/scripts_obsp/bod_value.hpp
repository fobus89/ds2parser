#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obsp::bod
{
// Тег значения в BOD (1 байт перед значением).
enum class Tag : std::uint8_t
{
    U32 = 2,         // u32
    F32 = 3,         // float
    U8 = 4,          // u8
    String = 5,      // FF, u16 длина, текст
    Object = 7,      // u32 id, затем объект
    Array = 9,       // u32 count, u8 flags (1 = map: key,value,...), элементы
    TypedMap = 10,   // либо 07 FC + NativeRef, либо u32 count, u8 1, пары key,value
    List = 11,       // u32 count, элементы
    Symbol = 15,     // символ (имя)
    NativeRef = 252, // u32 packageId, u64 resourceHash
    Null = 254,      // пустое значение, без данных
    ObjectRef = 255, // u32 id уже прочитанного объекта
};

// Ссылка на другую запись scripts.obsp: тот же ключ, что у RecordEntry.
struct NativeRef
{
    std::uint32_t packageId = 0;
    std::uint64_t resourceHash = 0;

    friend bool operator==(const NativeRef &, const NativeRef &) = default;
};

struct Symbol
{
    std::uint64_t hash = 0;
    std::string name;
};

struct Object;

struct Value
{
    Tag tag = Tag::Null;
    std::uint32_t integer = 0;              // U32, U8
    float number = 0;                       // F32
    std::string text;                       // String, Symbol
    std::optional<NativeRef> ref;           // NativeRef, TypedMap со ссылкой
    std::optional<std::uint32_t> objectId;  // ObjectRef или объект, записанный ссылкой
    std::shared_ptr<const Object> object;   // Object, записанный целиком
    bool isMap = false;                     // items идут парами key,value
    std::vector<Value> items;               // Array, List, TypedMap

    // строка или символ
    [[nodiscard]] bool isText() const noexcept { return tag == Tag::String || tag == Tag::Symbol; }
};

struct Property
{
    Symbol key;
    Value value;
};

struct Object
{
    static constexpr std::uint32_t kRootId = UINT32_MAX;

    std::uint32_t id = kRootId;
    std::uint8_t encoding = 0;                // 1 или 4
    std::optional<std::uint32_t> nativeTypeId; // только при encoding 4
    Symbol className;
    std::vector<Property> properties;

    [[nodiscard]] const Value *find(std::string_view name) const noexcept
    {
        for (const auto &p : properties)
            if (p.key.name == name)
                return &p.value;
        return nullptr;
    }
};
} // namespace obsp::bod
