#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bod_document.hpp"

namespace assets
{
    // Одна строка Object3D.Visuals: какую часть (Part) какого меша рисовать.
    //
    // Пример — описание armor/base_bootsa, две строки (левый и правый ботинок):
    //   <SkinMeshVisual> MeshName = "base_bootsa", MeshID = 0, RefNode = "Bone_Calf_L"
    //   <SkinMeshVisual> MeshName = "base_bootsa", MeshID = 1, RefNode = "Bone_Calf_R"
    struct PartVisual
    {
        std::string className; // SkinMeshVisual, ...
        std::string meshName;  // имя ресурса-меша
        std::uint32_t meshId = 0; // номер части в меше (mesh::Mesh::parts)
        std::string refNode;   // узел скелета, к которому привязана часть
        // Номер пакета (manifest.bin), где лежит меш; 0 — не указан, меш ищут от пакета описания.
        // Берётся из Checksum, и только у комнат: там это номер пакета (дерево Z1_TreePine_A — 10450, zone01_flora).
        // В описаниях из media.upak в Checksum лежит настоящая контрольная сумма (748878468) — она в u16 не помещается.
        std::uint16_t packageId = 0;
        // Запись-описание в ModelAssets::assets, из которой взята строка: узел refNode искать в её скелете.
        // У комнаты несколько описаний зовут один меш (скала Z1_Ridge_A_Full_A — шесть описаний), и узлы
        // в каждом названы одинаково: "0", "1", "2". Заполняет meshVisuals.
        std::size_t description = 0;
    };

    // все строки Visuals описания, у которых есть MeshName
    [[nodiscard]] inline std::vector<PartVisual> readPartVisuals(const obsp::bod::Document &doc)
    {
        std::vector<PartVisual> out;
        const auto *root = doc.rootObject();
        const auto *visuals = root ? root->find("Visuals") : nullptr;
        if (!visuals)
            return out;
        for (const auto &item : visuals->items)
        {
            const auto *o = doc.resolve(item);
            const auto *meshName = o ? o->find("MeshName") : nullptr;
            if (!meshName || !meshName->isText())
                continue;
            PartVisual v;
            v.className = o->className.name;
            v.meshName = meshName->text;
            if (const auto *id = o->find("MeshID"))
                v.meshId = id->integer;
            if (const auto *node = o->find("RefNode"); node && node->isText())
                v.refNode = node->text;
            if (const auto *package = o->find("Checksum"); package && package->integer <= 0xFFFF)
                v.packageId = static_cast<std::uint16_t>(package->integer);
            out.push_back(std::move(v));
        }
        return out;
    }
} // namespace assets
