#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include "asset_kind.hpp"
#include "bod_document.hpp"
#include "file_reader.hpp"
#include "model_assets.hpp"
#include "part_visual.hpp"

namespace assets
{
    // Какие части меша рисовать: строки Visuals из описаний, от которых к мешу есть связь.
    // Пустой список — описания у меша нет (тогда рисуются все его части).
    // У каждой строки записано, из какого описания она взята (PartVisual::description).
    // Запрос должен включать описания (Select::Descriptions), иначе связей не будет.
    [[nodiscard]] inline std::vector<PartVisual> meshVisuals(const ModelAssets &model, std::size_t meshIndex)
    {
        std::vector<PartVisual> out;
        const auto &meshName = model.assets[meshIndex].name;
        for (const auto description : model.parents(meshIndex, AssetKind::Description))
        {
            FileReader r{model.assets[description].resource.data()};
            for (auto &visual : readPartVisuals(obsp::bod::Document::parse(r)))
                if (ModelAssets::sameName(visual.meshName, meshName)) // регистр в описаниях гуляет
                {
                    visual.description = description;
                    out.push_back(std::move(visual));
                }
        }
        return out;
    }
} // namespace assets
