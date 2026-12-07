
#include <fstream>
#include <cstdint>
#include <cstdint>
#include <bit>
#include <print>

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

template <std::size_t N>
std::uint32_t readU32LE(const unsigned char *header)
{
    std::uint32_t value;
    std::memcpy(&value, header + N, sizeof(value));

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

    std::size_t count{};

    for (std::uint32_t i = 0; i < obspHeader.symbolCount; ++i)
    {
        NameEntry entry{file, obspHeader.maxNameLength};
        // std::println("{} {}", entry.hash, entry.name);
        count++;
    }
    std::println("{}", count);
    // char names[obspHeader.maxNameLength];
    // if (!file.read(names, sizeof(names)))
    //     return 2;

    return 0;
}