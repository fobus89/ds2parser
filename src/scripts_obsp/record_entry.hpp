#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "file_reader.hpp"
#include "record_kind.hpp"

namespace obsp
{
// 3. ОГЛАВЛЕНИЕ — первая запись начинается на байте tableOffset (639206).
// Смещение   Поле           Значение первой записи           Размер поля
// +0..7      fullHash       0x6642290F439403C3                   8 байт
// +8..15     resourceHash   0xC527EC788C8CB923                   8 байт
// +16..19    offset         1040168  (адрес данных в файле)      4 байта
// +20..23    size           1113     (длина блока данных)        4 байта
// +24..25    packageId      10424                                2 байта
// +26        kind           4                                    1 байт
// +27..34    nameHash       0xC527EC788C8CB923                   8 байт
// +35..50    rawTail        назначение не установлено           16 байт
// Итого за одну запись:                                         51 байт.
struct RecordEntry
{
    static constexpr std::size_t kSize = 51;

    std::uint64_t fullHash = 0;           // Хеш полного имени
    std::uint64_t resourceHash = 0;       // Хеш ресурса
    std::uint32_t offset = 0;             // Смещение блока от начала файла
    std::uint32_t size = 0;               // Размер блока
    std::uint16_t packageId = 0;          // ID пакета
    RecordKind kind{};                    // Тип записи
    std::uint64_t nameHash = 0;           // Хеш короткого имени
    std::array<std::uint8_t, 16> rawTail{}; // Неизвестные данные
    std::string fullName;                 // Текст по fullHash
    std::string shortName;                // Текст по nameHash

    explicit RecordEntry(FileReader &r)
    {
        fullHash = r.read_le<std::uint64_t>();
        resourceHash = r.read_le<std::uint64_t>();
        offset = r.read_le<std::uint32_t>();
        size = r.read_le<std::uint32_t>();
        packageId = r.read_le<std::uint16_t>();
        kind = static_cast<RecordKind>(r.read_le<std::uint8_t>());
        nameHash = r.read_le<std::uint64_t>();
        r.read(rawTail);
    }
};
} // namespace obsp
