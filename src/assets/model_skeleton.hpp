#pragma once

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

#include "asset_kind.hpp"
#include "bod_document.hpp"
#include "file_reader.hpp"
#include "model_assets.hpp"
#include "skeleton.hpp"

namespace assets
{
    // Скелеты всех описаний модели — чтобы найти узел, к которому привязана статичная часть.
    //
    // У описания части скелет свой (сундук: Chest_Rare_Base, Chest_Rare_Lid), а надетая часть
    // ссылается на узел основной модели (шлем — на кость головы). Поэтому узел ищется сначала
    // в описании самой части, потом в остальных — в порядке ресурсов, основное описание первым.
    // Запрос должен включать описания (Select::Descriptions).
    class ModelSkeleton
    {
    public:
        explicit ModelSkeleton(const ModelAssets &model)
        {
            for (std::size_t i = 0; i < model.assets.size(); ++i)
            {
                if (model.assets[i].kind != AssetKind::Description)
                    continue;
                FileReader r{model.assets[i].resource.data()};
                skeletons_.emplace_back(i, skeleton::Skeleton{obsp::bod::Document::parse(r)});
            }
        }

        // узел name для части, описанной ресурсом description; nullptr — узла нет ни в одном скелете
        [[nodiscard]] const skeleton::Node *find(std::string_view name, std::size_t description) const noexcept
        {
            for (const auto &[index, skeleton] : skeletons_)
                if (index == description)
                    if (const auto *node = skeleton.find(name))
                        return node;
            for (const auto &[index, skeleton] : skeletons_)
                if (const auto *node = skeleton.find(name))
                    return node;
            return nullptr;
        }

    private:
        std::vector<std::pair<std::size_t, skeleton::Skeleton>> skeletons_; // номер описания → скелет
    };
} // namespace assets
