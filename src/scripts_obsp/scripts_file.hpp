#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "file_reader.hpp"
#include "header.hpp"
#include "name_entry.hpp"
#include "record_entry.hpp"

namespace obsp
{
// Весь scripts.obsp без блоков данных: заголовок, имена, оглавление.
// Имена уже подставлены в записи (fullName, shortName).
struct ScriptsFile
{
    Header header;
    std::vector<NameEntry> names;
    std::vector<RecordEntry> records;

    explicit ScriptsFile(FileReader &r)
        : header{r}
    {
        // 2. Имена — идут сразу за заголовком
        names.reserve(header.symbolCount);
        for (std::uint32_t i = 0; i < header.symbolCount; ++i)
            names.emplace_back(r, header.maxNameLength);

        // 3. Оглавление
        r.seek(header.tableOffset);
        records.reserve(header.recordCount);
        for (std::uint32_t i = 0; i < header.recordCount; ++i)
            records.emplace_back(r);

        std::unordered_map<std::uint64_t, const std::string *> namesByHash;
        namesByHash.reserve(names.size());
        for (const auto &entry : names)
            namesByHash.emplace(entry.hash, &entry.name);

        for (auto &record : records)
        {
            record.fullName = *namesByHash.at(record.fullHash);
            record.shortName = *namesByHash.at(record.nameHash);
        }
    }
};
} // namespace obsp
