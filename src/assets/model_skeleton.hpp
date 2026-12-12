#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

#include "asset_kind.hpp"
#include "bod_document.hpp"
#include "clip.hpp"
#include "file_reader.hpp"
#include "math3d.hpp"
#include "model_assets.hpp"
#include "pose.hpp"
#include "skeleton.hpp"

namespace assets
{
    // Скелеты всех описаний модели и их текущая поза.
    //
    // У описания части скелет свой (сундук: Chest_Rare_Base, Chest_Rare_Lid), а надетая часть
    // ссылается на узел основной модели (шлем — на кость головы). Поэтому узел ищется сначала
    // в описании самой части, потом в остальных — в порядке ресурсов, основное описание первым.
    // Запрос должен включать описания (Select::Descriptions).
    //
    // Поза — матрица «узел → модель» для каждого узла. Сначала это поза покоя; bind() + pose() ставят
    // кадр клипа, rest() возвращает покой. find() отдаёт указатель на матрицу узла: он не меняется,
    // пока жив ModelSkeleton, а сама матрица обновляется при смене позы.
    class ModelSkeleton
    {
    public:
        ModelSkeleton() = default;

        explicit ModelSkeleton(const ModelAssets &model)
        {
            for (std::size_t i = 0; i < model.assets.size(); ++i)
            {
                if (model.assets[i].kind != AssetKind::Description)
                    continue;
                FileReader r{model.assets[i].resource.data()};
                Rig rig{i, skeleton::Skeleton{obsp::bod::Document::parse(r)}, {}, {}};
                rigs_.push_back(std::move(rig));
            }
            rest();
        }

        ModelSkeleton(const ModelSkeleton &) = delete; // наружу розданы указатели на матрицы
        ModelSkeleton &operator=(const ModelSkeleton &) = delete;
        ModelSkeleton(ModelSkeleton &&) = default;
        ModelSkeleton &operator=(ModelSkeleton &&) = default;

        // Тот же скелет, поставленный в другое место: все узлы сдвинуты матрицей root.
        // Так один предмет (лестница) ставится в мир много раз — у каждого места свой скелет.
        [[nodiscard]] ModelSkeleton placedAt(const math3d::Mat4 &root) const
        {
            ModelSkeleton out;
            out.rigs_ = rigs_;
            for (auto &rig : out.rigs_)
                for (auto &node : rig.skeleton.nodes)
                    node.world = math3d::multiply(root, node.world);
            out.rest();
            return out;
        }

        // матрица узла name для части, описанной ресурсом description; nullptr — узла нет ни в одном скелете
        [[nodiscard]] const math3d::Mat4 *find(std::string_view name, std::size_t description) const noexcept
        {
            const auto in = [&](const Rig &rig) -> const math3d::Mat4 * {
                for (std::size_t i = 0; i < rig.skeleton.nodes.size(); ++i)
                    if (rig.skeleton.nodes[i].name == name)
                        return &rig.worlds[i];
                return nullptr;
            };
            for (const auto &rig : rigs_)
                if (rig.description == description)
                    if (const auto *world = in(rig))
                        return world;
            for (const auto &rig : rigs_)
                if (const auto *world = in(rig))
                    return world;
            return nullptr;
        }

        // поза покоя
        void rest()
        {
            for (auto &rig : rigs_)
            {
                rig.worlds.resize(rig.skeleton.nodes.size());
                for (std::size_t i = 0; i < rig.worlds.size(); ++i)
                    rig.worlds[i] = rig.skeleton.nodes[i].world;
            }
        }

        // Привязать клип: найти для его дорожек узлы в каждом скелете (по именам костей).
        // Возвращает, сколько дорожек нашли свой узел; дорожки для чужих костей (оружие, конь) остаются без узла.
        std::size_t bind(const anim::Clip &clip)
        {
            rest(); // скелеты, которых клип не касается, стоят в покое
            std::size_t bound = 0;
            for (auto &rig : rigs_)
            {
                rig.binding = anim::Binding{clip, rig.skeleton};
                bound += rig.binding.bound;
            }
            return bound;
        }

        // поставить кадр клипа, привязанного через bind()
        void pose(const anim::Clip &clip, float frame)
        {
            for (auto &rig : rigs_)
                if (rig.binding.bound != 0)
                    anim::pose(rig.skeleton, clip, rig.binding, frame, rig.worlds);
        }

        [[nodiscard]] std::size_t nodeCount() const noexcept
        {
            std::size_t count = 0;
            for (const auto &rig : rigs_)
                count += rig.skeleton.nodes.size();
            return count;
        }

    private:
        struct Rig
        {
            std::size_t description = 0; // номер ресурса-описания в ModelAssets
            skeleton::Skeleton skeleton;
            std::vector<math3d::Mat4> worlds; // текущая поза
            anim::Binding binding;            // дорожки привязанного клипа → узлы
        };

        std::vector<Rig> rigs_;
    };
} // namespace assets
