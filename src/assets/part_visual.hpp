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
            out.push_back(std::move(v));
        }
        return out;
    }
} // namespace assets
