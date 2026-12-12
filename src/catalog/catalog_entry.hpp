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
    //
    // Комната (kind = Room) — пакет окружения из manifest.bin (путь "environments", архив maps.upak):
    // в scripts.obsp её нет, описания лежат в самом пакете (см. assets::AssetQuery). У комнаты заполнены
    // только name (имя пакета), descriptionClass и package.
    //
    // Локация (kind = Area) — комнаты одного места (см. world::areas): name = "TriStone" — название места
    // в игре, descriptionClass = "Z1_MakersVillage" — его обозначение, attachments — имена её комнат,
    // objectRooms — регионы без своей комнаты, в которых есть только расставленное (см. world::Area),
    // package пуст. Своих ресурсов у локации нет: открыть её — значит открыть её комнаты.
    struct Entry
    {
        enum class Kind
        {
            Model, // класс или описание из scripts.obsp
            Room,  // пакет окружения
            Area,  // локация: несколько комнат одного места (город, подземелье)
        };

        Kind kind = Kind::Model;
        std::string name;                                     // короткое имя класса или описания
        const obsp::RecordEntry *classRecord = nullptr;       // класс; nullptr — описание без класса
        const obsp::RecordEntry *descriptionRecord = nullptr; // запись-описание; nullptr — описание внутри класса
        std::string descriptionClass;                         // класс описания: CharacterDesc, KinematicActorDesc...
        std::string visual;                                   // основной меш
        std::vector<std::string> attachments;                 // присоединённые части
        std::vector<std::string> objectRooms;                 // у локации: регионы без комнаты, только расставленное
        const manifest::PackageEntry *package = nullptr;      // пакет из manifest.bin

        // запись, по которой сущность найдена (класс, а если его нет — описание); у комнаты записи нет
        [[nodiscard]] const obsp::RecordEntry *record() const noexcept { return classRecord ? classRecord : descriptionRecord; }
    };
} // namespace catalog
