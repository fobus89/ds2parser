
#include <fstream>
#include <cstdint>
#include <cstdint>
#include <bit>
#include <print>

// std::uint32_t readU32LE(const unsigned char *p)
// {
//     return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
// }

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