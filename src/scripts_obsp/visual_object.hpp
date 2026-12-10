#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace obsp
{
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

// План сборки объектов (ещё не реализовано):
//
// std::vector<VisualObject> objects;
//
// for (std::size_t i = 0; i < recordEntries.size(); ++i)
// {
//     const auto &record = recordEntries[i];
//     if (record.kind != RecordKind::ClassDeclaration)
//         continue;
//
//     // Читаем класс и получаем его описание BOD.
//     // Если Description — ссылка, находим запись по (packageId, resourceHash).
//     auto desc = resolveDescription(record);
//     if (!desc)
//         continue;
//
//     VisualObject obj;
//     obj.recordIndex = i;
//     obj.name = namesByHash.at(record.nameHash);
//     obj.mainVisual = readMainVisual(*desc);   // Visual или VisualDesc
//     obj.attachments = readAttachments(*desc); // Элементы AttachVisuals
//
//     if (!obj.mainVisual && obj.attachments.empty())
//         continue;
//
//     objects.push_back(std::move(obj)); // Один объект, вместе со всеми частями
// }
} // namespace obsp
