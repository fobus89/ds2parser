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
