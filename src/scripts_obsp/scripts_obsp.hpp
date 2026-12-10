#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "file_reader.hpp"
#include "mapped_file.hpp"

#include "bod_document.hpp"
#include "bod_value.hpp"
#include "class_declaration.hpp"
#include "header.hpp"
#include "name_entry.hpp"
#include "record_entry.hpp"
#include "record_kind.hpp"
#include "scripts_file.hpp"

namespace obsp
{
// Файл scripts.obsp целиком: открывает, разбирает и даёт доступ к данным.
//
//   const obsp::ScriptsObsp scripts{"path/to/scripts.obsp"};
//   for (const auto &record : scripts.records())
//       auto bytes = scripts.data(record);
//
// Сам держит файл открытым (MappedFile), поэтому всё, что он отдаёт
// (span, FileReader), живёт столько же, сколько объект ScriptsObsp.
class ScriptsObsp
{
public:
    explicit ScriptsObsp(const std::filesystem::path &path)
        : file_{path}, parsed_{parse(file_)}
    {
        byKey_.reserve(parsed_.records.size());
        for (std::size_t i = 0; i < parsed_.records.size(); ++i)
        {
            const auto &rec = parsed_.records[i];
            if (!byKey_.emplace(key(rec.packageId, rec.resourceHash), i).second)
                throw std::runtime_error("OBSP: две записи с одним (packageId, resourceHash): " + rec.fullName);
        }
    }

    // --- разобранные части ----------------------------------------------

    [[nodiscard]] const Header &header() const noexcept { return parsed_.header; }
    [[nodiscard]] const std::vector<NameEntry> &names() const noexcept { return parsed_.names; }
    [[nodiscard]] const std::vector<RecordEntry> &records() const noexcept { return parsed_.records; }

    // запись по ссылке из BOD (packageId + resourceHash), или nullptr
    [[nodiscard]] const RecordEntry *findRecord(const bod::NativeRef &ref) const
    {
        const auto it = byKey_.find(key(ref.packageId, ref.resourceHash));
        return it == byKey_.end() ? nullptr : &parsed_.records[it->second];
    }

    // запись по полному имени ("пакет/имя"), или nullptr
    [[nodiscard]] const RecordEntry *findRecord(std::string_view fullName) const
    {
        const auto it = std::ranges::find(parsed_.records, fullName, &RecordEntry::fullName);
        return it == parsed_.records.end() ? nullptr : &*it;
    }

    // --- 4. данные записи -----------------------------------------------

    // сырые байты блока данных записи (без копирования)
    [[nodiscard]] std::span<const unsigned char> data(const RecordEntry &record) const
    {
        FileReader r{file_};
        r.seek(record.offset);
        return r.next(record.size); // бросит исключение, если блок выходит за файл
    }

    // ридер только по байтам этой записи
    [[nodiscard]] FileReader reader(const RecordEntry &record) const
    {
        return FileReader{data(record)};
    }

    [[nodiscard]] ClassDeclaration classDeclaration(const RecordEntry &record) const
    {
        if (record.kind != RecordKind::ClassDeclaration)
            throw std::invalid_argument("OBSP: запись " + record.fullName + " не ClassDeclaration");
        FileReader r = reader(record);
        ClassDeclaration cls{r};
        if (cls.fullHash != record.fullHash || cls.packageId != record.packageId ||
            cls.resourceHash != record.resourceHash)
            throw std::runtime_error("OBSP: класс " + record.fullName + " не совпадает со своей записью в оглавлении");
        return cls;
    }

    // разобранный BOD-объект записи (всё, кроме ClassDeclaration)
    [[nodiscard]] bod::Document bod(const RecordEntry &record) const
    {
        if (record.kind == RecordKind::ClassDeclaration)
            throw std::invalid_argument("OBSP: запись " + record.fullName + " — ClassDeclaration, а не BOD");
        FileReader r = reader(record);
        return bod::Document::parse(r);
    }

    [[nodiscard]] std::size_t fileSize() const noexcept { return file_.size(); }

private:
    static ScriptsFile parse(const MappedFile &file)
    {
        FileReader r{file};
        return ScriptsFile{r};
    }

    struct Key
    {
        std::uint32_t packageId = 0;
        std::uint64_t resourceHash = 0;
        friend bool operator==(const Key &, const Key &) = default;
    };

    struct KeyHash
    {
        std::size_t operator()(const Key &k) const noexcept
        {
            return std::hash<std::uint64_t>{}(k.resourceHash ^ (std::uint64_t{k.packageId} << 48));
        }
    };

    static Key key(std::uint32_t packageId, std::uint64_t resourceHash) noexcept { return {packageId, resourceHash}; }

    MappedFile file_;     // объявлен первым: должен жить дольше всего остального
    ScriptsFile parsed_;
    std::unordered_map<Key, std::size_t, KeyHash> byKey_; // (packageId, resourceHash) -> индекс записи
};
} // namespace obsp
