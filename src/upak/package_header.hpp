#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

#include "file_reader.hpp"

namespace upak
{
    // Пакет (.obp) внутри media.upak — начинается на PackageEntry::archiveOffset.
    // Такой же файл лежит распакованным в extracting_files/media/<путь>/<имя>.obp.
    //
    // Смещение   Поле             Пример (death)    Размер
    // +0..4      magic            "OBPK\0"          5 байт
    // +5..8      version          9                 4 байта
    // +9..16     unknown1                           8 байт
    // +17..20    tableOffset      58260             4 байта   таблица размеров ресурсов
    // +21..24    tableLength      21450             4 байта
    // +25..28    dataOffset       79872             4 байта   начало сжатых данных
    // +29        blockLayout      0                 1 байт    как сжаты данные (см. ниже)
    // +30..33    referenceCount   9                 4 байта   число u64 после заголовка (назначение не установлено)
    // +34..37    resourceCount    1286              4 байта
    // +38..45    unknown3                           8 байт
    // Итого:                                       46 байт.
    struct PackageHeader
    {
        static constexpr std::size_t kSize = 46;
        static constexpr std::string_view kMagic{"OBPK\0", 5};
        static constexpr std::uint32_t kVersion = 9;

        // blockLayout — как разложены сжатые данные (проверено на всех 1138 пакетах media.upak):
        //   0 — один zlib-блок на весь пакет (1133 пакета, death: 28 МБ → 46 МБ);
        //   1 — у каждого ресурса свой блок (5 пакетов, armor: 1453 блока на 788 МБ).
        static constexpr std::uint8_t kSingleBlock = 0;
        static constexpr std::uint8_t kBlockPerResource = 1;

        std::uint32_t version = 0;
        std::array<std::uint8_t, 8> unknown1{};
        std::uint32_t tableOffset = 0;
        std::uint32_t tableLength = 0;
        std::uint32_t dataOffset = 0;
        std::uint8_t blockLayout = 0;
        std::uint32_t referenceCount = 0;
        std::uint32_t resourceCount = 0;
        std::array<std::uint8_t, 8> unknown3{};

        explicit PackageHeader(FileReader &r)
        {
            if (r.next_string(kMagic.size()) != kMagic)
                throw std::runtime_error("OBPK: неверная подпись пакета");
            version = r.read_le<std::uint32_t>();
            if (version != kVersion)
                throw std::runtime_error("OBPK: неизвестная версия " + std::to_string(version));
            r.read(unknown1);
            tableOffset = r.read_le<std::uint32_t>();
            tableLength = r.read_le<std::uint32_t>();
            dataOffset = r.read_le<std::uint32_t>();
            blockLayout = r.read_le<std::uint8_t>();
            if (blockLayout != kSingleBlock && blockLayout != kBlockPerResource)
                throw std::runtime_error("OBPK: неизвестная раскладка блоков " + std::to_string(blockLayout));
            referenceCount = r.read_le<std::uint32_t>();
            resourceCount = r.read_le<std::uint32_t>();
            r.read(unknown3);
        }
    };
} // namespace upak
