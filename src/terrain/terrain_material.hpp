#pragma once

#include <cctype>
#include <optional>
#include <string>
#include <string_view>

#include "bod_document.hpp"
#include "scripts_obsp.hpp"

namespace terrain
{
    // Материал земли — запись scripts.obsp "base/<имя маленькими буквами>", BOD класса TerrainMaterialDesc.
    // Плитка называет свои материалы по именам (TerrainNode::materials).
    //
    // Пример — base/z1_grass_desat:
    //   PackageName  = "zone_01_terrain_corruption"   пакет media.upak с текстурами
    //   DifEmisMap   = "Z1_grass_desat_diff"          цвет
    //   NormSpecMap  = "Z1_grass_norm"                нормали; блеск, судя по имени параметра, в альфе
    //   DiffuseScale = 200                            у травы 200, у скалы 500. Считаем, что это размер одного
    //                                                 повтора текстуры в единицах мира — на глаз не проверено
    //   дальше — трава поверх земли (PrimaryFlora...), её мы не рисуем
    struct TerrainMaterial
    {
        std::string name;    // как в плитке: "Z1_grass_desat"
        std::string package;
        std::string diffuse;
        std::string normal;
        float scale = 100;

        TerrainMaterial(std::string_view materialName, const obsp::bod::Document &doc) : name{materialName}
        {
            const auto *root = doc.rootObject();
            if (!root)
                return;
            const auto text = [&](std::string_view key, std::string &out) {
                if (const auto *v = root->find(key); v && v->isText())
                    out = v->text;
            };
            text("PackageName", package);
            text("DifEmisMap", diffuse);
            text("NormSpecMap", normal);
            if (const auto *v = root->find("DiffuseScale"); v && v->tag == obsp::bod::Tag::F32 && v->number > 0)
                scale = v->number;
        }
    };

    // материал земли по имени из плитки; nullopt — записи base/<имя> нет или она другого класса
    [[nodiscard]] inline std::optional<TerrainMaterial> findTerrainMaterial(const obsp::ScriptsObsp &scripts,
                                                                           std::string_view name)
    {
        std::string record = "base/";
        for (const char c : name)
            record += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto *found = scripts.findRecord(record);
        if (!found)
            return std::nullopt;
        const auto doc = scripts.bod(*found);
        const auto *root = doc.rootObject();
        if (!root || root->className.name != "TerrainMaterialDesc")
            return std::nullopt;
        return TerrainMaterial{name, doc};
    }
} // namespace terrain
