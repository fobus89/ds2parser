#pragma once

#include <string>
#include <vector>

#include "package_entry.hpp"
#include "record_entry.hpp"

namespace catalog
{
    // Одна видимая сущность для списка: модель целиком, а не её части.
    //
    // Класс (ClassDeclaration) → его описание (Description, BOD-объект) →
    //   Visual        — основной меш ("death"),
    //   AttachVisuals — присоединённые части ("armor/base_bodya", "armor/base_bootsa", ...).
    // Части живут внутри записи и отдельными записями в каталог не попадают.
    struct Entry
    {
        std::string name;                                     // короткое имя класса или описания
        const obsp::RecordEntry *classRecord = nullptr;       // класс; nullptr — описание без класса
        const obsp::RecordEntry *descriptionRecord = nullptr; // запись-описание; nullptr — описание внутри класса
        std::string descriptionClass;                         // класс описания: CharacterDesc, KinematicActorDesc...
        std::string visual;                                   // основной меш
        std::vector<std::string> attachments;                 // присоединённые части
        const manifest::PackageEntry *package = nullptr;      // пакет из manifest.bin

        // запись, по которой сущность найдена (класс, а если его нет — описание)
        [[nodiscard]] const obsp::RecordEntry &record() const { return classRecord ? *classRecord : *descriptionRecord; }
    };
} // namespace catalog
