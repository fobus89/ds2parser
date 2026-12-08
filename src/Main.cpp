#include "endian.hpp"

#include <fstream>
#include <cstdint>
#include <cstdint>
#include <bit>
#include <print>
#include <vector>
#include <tuple>
#include <ranges>
#include <unordered_map>

// std::uint32_t readU32LE(const unsigned char *p)
// {
//     return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
// }

// 1. ЗАГОЛОВОК — начинается на байте 0.
// Смещение   Поле           Значение                          Размер поля
// +0..4      magic          "OBSP\0"                             5 байт
// +5..8      version        10                                   4 байта
// +9..12     unknown        1                                    4 байта
// +13..16    recordCount    7862                                 4 байта
// +17..20    tableOffset    639206                               4 байта
// +21..24    symbolCount    15520                                4 байта
// +25..28    maxNameLength  74                                   4 байта

// Итого за заголовок:                                           29 байт.
// 2. ИМЕНА — первая запись начинается на байте 29.
// Смещение   Поле           Значение первой записи           Размер поля
// +0..7      hash           0x6642290F439403C3                   8 байт
// +8..11     length         27                                   4 байта
// +12..38    text           "sh_plinth/plinth_animations"       27 байт
// Итого за первое имя: 8 + 4 + 27 =                             39 байт.
// Итого за любое имя:                                     12 + length байт.
// Итого за 15520 имён:                                      639177 байт.

// 3. ОГЛАВЛЕНИЕ — первая запись начинается на байте 639206.
// Смещение   Поле           Значение первой записи           Размер поля
// +0..7      fullHash       0x6642290F439403C3                   8 байт
// +8..15     resourceHash   0xC527EC788C8CB923                   8 байт
// +16..19    offset         1040168  (адрес данных в файле)      4 байта
// +20..23    size           1113     (длина блока данных)        4 байта
// +24..25    packageId      10424                                2 байта
// +26        kind           4                                    1 байт
// +27..34    nameHash       0xC527EC788C8CB923                   8 байт
// +35..50    rawTail        назначение не установлено           16 байт
// Итого за одну запись: 8 + 8 + 4 + 4 + 2 + 1 + 8 + 16 = 51 байт.
// Итого за 7862 записи:                                    400962 байта.

// 4. ДАННЫЕ — первый блок начинается на байте 1040168.
// Ниже разобран именно первый блок: BOD-объект класса AnimationList.
// Смещение   Поле                                 Значение         Размер
// +0..2      Подпись                              "BOD"           3 байта
// +3..15     Остаток заголовка BOD                сырые данные   13 байт
// +16        Способ записи объекта                1               1 байт
// +17        Способ записи имени класса           1               1 байт
// +18..25    Хеш имени класса                                     8 байт
// +26..27    Длина имени класса                   13              2 байта
// +28..40    Имя класса                           AnimationList  13 байт
// +41..44    Количество свойств                   1               4 байта
// +45        Способ записи имени свойства         1               1 байт
// +46..53    Хеш имени свойства                                   8 байт
// +54..55    Длина имени свойства                 10              2 байта
// +56..65    Имя свойства                         Animations     10 байт
// +66        Тип значения свойства                9               1 байт
// +67..70    Количество элементов                 6               4 байта
// +71        Флаг массива                         0               1 байт
// +72..324   Элемент массива [0]                                253 байта
// +325..515  Элемент массива [1]                                191 байт
// +516..637  Элемент массива [2]                                122 байта
// +638..868  Элемент массива [3]                                231 байт
// +869..991  Элемент массива [4]                                123 байта
// +992..1112 Элемент массива [5]                                121 байт
// Итого за первый блок, совпадает с полем size:                1113 байт.
// Итого за всю область данных:                            17294331 байт.

// template <std::size_t N>
// std::uint32_t readU32LE(const unsigned char *header)
// {
//     std::uint32_t value;
//     std::memcpy(&value, header + N, sizeof(value));

//     if constexpr (std::endian::native == std::endian::big)
//     {
//         value = std::byteswap(value);
//     }

//     return value;
// }

enum class RecordKind : std::uint8_t
{
    ClassDeclaration = 0,
    MixedObjects = 1, // Например, VisualList и ItemGeneratorTable
    CharacterMoveStateList = 2,
    SoundList = 3,
    AnimationList = 4,
    CharacterConditionalList = 5,
    InputWindowList = 6,
    HitInfoList = 7,
    ObjectDescription = 8, // Например, DeathDesc, WeaponDesc, ItemDesc
    ModuleSystem = 9,
    TerrainMaterialDesc = 14,
    FloatTable = 15,
};
static_assert(sizeof(RecordKind) == 1);

template <std::unsigned_integral T, std::size_t Offset = 0>
    requires(!std::same_as<T, bool>)
T readULE(const unsigned char *data)
{
    T value;
    std::memcpy(&value, data + Offset, sizeof(value));

    if constexpr (std::endian::native == std::endian::big)
    {
        value = std::byteswap(value);
    }

    return value;
}

// /Users/xotamxudoyberganov/dev/cpp/d2_asset_parser_cpp/extracting_files
// manifest.bin
// scripts.obsp
struct ObspHeader
{
    const char magic[5];
    const std::uint32_t version;
    const std::uint32_t unknown;
    const std::uint32_t recordCount;
    const std::uint32_t tableOffset;
    const std::uint32_t symbolCount;
    const std::uint32_t maxNameLength;

    explicit ObspHeader(const char (&header)[29])
        : magic{header[0], header[1], header[2], header[3], header[4]},
          version(readField<5>(header)),
          unknown(readField<9>(header)),
          recordCount(readField<13>(header)),
          tableOffset(readField<17>(header)),
          symbolCount(readField<21>(header)),
          maxNameLength(readField<25>(header))
    {
    }

private:
    template <std::size_t Offset>
    static std::uint32_t readField(const char (&header)[29])
    {
        static_assert(Offset + 4 <= 29);
        return readU32LE<Offset>(
            reinterpret_cast<const unsigned char *>(header));
    }
};

struct NameEntry
{
    std::uint64_t hash;
    std::string name;

    NameEntry(std::istream &file, std::uint32_t maxNameLength)
    {
        unsigned char prefix[12]; // 8 байт хеша + 4 байта длины
        if (!file.read(reinterpret_cast<char *>(prefix), sizeof(prefix)))
            throw std::runtime_error("Cannot read name entry");

        hash = std::uint64_t{readU32LE<0>(prefix)} | (std::uint64_t{readU32LE<4>(prefix)} << 32);

        const auto len = readU32LE<8>(prefix);
        if (len > maxNameLength)
            throw std::runtime_error("Invalid name length");

        name.resize(len);
        if (!file.read(name.data(), len))
            throw std::runtime_error("Cannot read name text");
    }
};

struct RecordEntry
{
    std::uint64_t fullHash;               // +0..7    Хеш полного имени, 8 байт
    std::uint64_t resourceHash;           // +8..15   Хеш ресурса, 8 байт
    std::uint32_t offset;                 // +16..19  Смещение блока от начала файла, 4 байта
    std::uint32_t size;                   // +20..23  Размер блока, 4 байта
    std::uint16_t packageId;              // +24..25  ID пакета, 2 байта
    RecordKind kind;                      // +26      Тип записи, 1 байт
    std::uint64_t nameHash;               // +27..34  Хеш короткого имени, 8 байт
    std::array<std::uint8_t, 16> rawTail; // +35..50  Неизвестные данные, 16 байт
    std::string fullName;                 // Текст по fullHash
    std::string shortName;                // Текст по nameHash

    explicit RecordEntry(std::istream &file)
    {
        unsigned char data[51];
        if (!file.read(reinterpret_cast<char *>(data), sizeof(data)))
        {
            throw std::runtime_error("Cannot read 51-byte OBSP record");
        }

        fullHash = readU64LE<0>(data);
        resourceHash = readU64LE<8>(data);
        offset = readU32LE<16>(data);
        size = readU32LE<20>(data);
        packageId = readULE<std::uint16_t, 24>(data);
        kind = static_cast<RecordKind>(data[26]);
        nameHash = readU64LE<27>(data);
        std::memcpy(rawTail.data(), data + 35, rawTail.size());
    }
};

struct ResourceRef
{
    std::uint32_t packageId;
    std::uint64_t resourceHash;
};

using VisualRef = std::variant<std::string, ResourceRef>;

struct VisualObject
{
    std::size_t recordIndex;             // Какая запись породила этот объект
    std::string name;                    // Имя для показа
    std::optional<VisualRef> mainVisual; // Основная визуальная ссылка
    std::vector<VisualRef> attachments;  // Все присоединённые части
};

int main()
{
    std::array<char, 64 * 1024> buffer;

    std::ifstream file;

    file.open("/Users/xotamxudoyberganov/dev/cpp/d2_asset_parser_cpp/extracting_files/scripts.obsp", std::ios::binary);

    file.rdbuf()->pubsetbuf(buffer.data(), buffer.size());

    if (!file)
        return 1; // Не удалось открыть файл

    char header[29];
    if (!file.read(header, sizeof(header)))
        return 2; // Файл короче заголовка

    ObspHeader obspHeader{header};

    std::println("magic={:?} version={} unknown={} recordCount={} tableOffset={} symbolCount={} maxNameLength={}",
                 std::string_view{obspHeader.magic, 4},
                 obspHeader.version,
                 obspHeader.unknown,
                 obspHeader.recordCount,
                 obspHeader.tableOffset,
                 obspHeader.symbolCount,
                 obspHeader.maxNameLength);

    std::vector<NameEntry> nameEntries;
    nameEntries.reserve(obspHeader.symbolCount);
    for (std::uint32_t i = 0; i < obspHeader.symbolCount; ++i)
    {
        nameEntries.emplace_back(file, obspHeader.maxNameLength);
    }

    std::vector<RecordEntry> recordEntries;
    recordEntries.reserve(obspHeader.recordCount);
    for (std::size_t i = 0; i < obspHeader.recordCount; ++i)
    {
        recordEntries.emplace_back(file);
    }

    std::unordered_map<std::uint64_t, std::string> namesByHash;
    namesByHash.reserve(nameEntries.size());

    for (const auto &entry : nameEntries)
    {
        namesByHash.emplace(entry.hash, entry.name);
    }

    // Подставляем оба имени прямо в существующие записи
    for (auto &record : recordEntries)
    {
        record.fullName = namesByHash.at(record.fullHash);
        record.shortName = namesByHash.at(record.nameHash);
    }

    // std::vector<VisualObject> objects;

    // for (std::size_t i = 0; i < recordEntries.size(); ++i)
    // {
    //     const auto &record = recordEntries[i];
    //     if (record.kind != RecordKind::ClassDeclaration)
    //         continue;

    //     // Читаем класс и получаем его описание BOD.
    //     // Если Description — ссылка, находим запись по (packageId, resourceHash).
    //     auto desc = resolveDescription(record);
    //     if (!desc)
    //         continue;

    //     VisualObject obj;
    //     obj.recordIndex = i;
    //     obj.name = namesByHash.at(record.nameHash);
    //     obj.mainVisual = readMainVisual(*desc);   // Visual или VisualDesc
    //     obj.attachments = readAttachments(*desc); // Элементы AttachVisuals

    //     if (!obj.mainVisual && obj.attachments.empty())
    //         continue;

    //     objects.push_back(std::move(obj)); // Один объект, вместе со всеми частями
    // }

    return 0;
    for (const RecordEntry &record : recordEntries)
    {
        file.seekg(record.offset, std::ios::beg);
        if (!file)
            return 2;

        std::vector<char> data(record.size);
        if (!file.read(data.data(), record.size))
            return 2;

        if (record.kind == RecordKind::ClassDeclaration)
        {
            if (data.size() < 12)
                return 2;

            const auto *bytes = reinterpret_cast<const unsigned char *>(data.data());
            const auto version = readU32LE<0>(bytes);
            const auto symbolCount = readU32LE<4>(bytes);
            const auto maxNameLength = readU32LE<8>(bytes);

            if (version != 1)
                return 2;

            std::println("Класс: имён={}, макс. длина={}", symbolCount, maxNameLength);
            // С байта 12 начинается локальная таблица имён этого класса.
        }
        else
        {
            if (data.size() < 17)
                return 2;
            if (std::memcmp(data.data(), "BOD", 3) != 0)
                return 2;

            const auto objectEncoding = static_cast<unsigned char>(data[16]);
            std::println("BOD: размер={}, код объекта={}", data.size(), objectEncoding);
            // Первые 16 байт — заголовок BOD.
            // Байт 16 указывает, как читать корневой объект дальше.
        }
    }

    return 0;

    std::println("Имена: {}, записи: {}, позиция: {}",
                 nameEntries.size(),
                 recordEntries.size(),
                 static_cast<std::streamoff>(file.tellg()));

    auto classes = recordEntries | std::views::filter([](const RecordEntry &record)
                                                      { return record.kind == RecordKind::ClassDeclaration; });

    std::println("Классов: {}", std::ranges::distance(classes));
    return 0;
}

// manifest.bin — разметка твоего файла.
//
// 1. НАЧАЛО ФАЙЛА
// Смещение    Поле            Значение                        Размер
// 0..3        version         13                              4 байта
// 4..43       unknown         парсер пропускает              40 байт
// 44..47      pathCount       45                              4 байта
// 48..51      unknown         45 в этом файле                 4 байта
// Итого до первой записи пути:                               52 байта.

// 2. ПУТИ — 45 записей, первая начинается на байте 52.
// Смещения относительно начала каждой записи:
// +0..7       pathHash        хеш текста пути                 8 байт
// +8..11      length          длина текста L                  4 байта
// +12...      text            сам путь                        L байт
// Итого за одну запись:                                  12 + L байт.
// Первый путь пустой: L = 0. Вторая запись начинается с байта 64.
// Итого за все записи путей:                               1534 байта.

// 3. АРХИВЫ — счётчик начинается на байте 1586.
// 1586..1589  archiveCount    2                               4 байта
//
// Каждая запись архива:
// +0          unknown         255 в обеих записях             1 байт
// +1..2       length          длина имени L                   2 байта
// +3...       name            имя архива                      L байт
// Итого за одну запись:                                   3 + L байт.
// Архив [0]: "media" → media.upak. Архив [1]: "maps" → maps.upak.

// 4. ПАКЕТЫ — здесь ищешь ID из RecordEntry.
// 1605..1608  packageCount    1926                            4 байта
// 1609        начало первой записи пакета
//
// Пример: запись пакета "death" начинается на байте 2081.
// Смещения ниже — относительно начала именно этой записи.
// +0          nameLength      5                               1 байт
// +1..5       name            "death"                         5 байт
// +6..13      hash            0x8C882C7C958E9802              8 байт
// +14..15     packageId       10049  ← сравниваешь с record.packageId
//                                                             2 байта
// +16..17     pathIndex       5 → paths[5] = "characters"     2 байта
// +18         dependencyCount 8                               1 байт
// +19..34     dependencies    8 ID пакетов по 2 байта        16 байт
// +35         unknown         1                               1 байт
// +36         archiveId       0 → media.upak                  1 байт
// +37         unknown         0                               1 байт
// +38         unknown         1                               1 байт
// +39..46     archiveOffset   825704448                       8 байт
// Итого за запись "death":                                   47 байт.
// Итого за любую запись: 26 + nameLength + 2 * dependencyCount байт.