#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "math3d.hpp"
#include "model_skeleton.hpp"
#include "part.hpp"
#include "vertex.hpp"

namespace assets
{
    // Куда поставить часть меша в модели — в текущей позе скелета (ModelSkeleton).
    //
    // Static: вершины записаны в координатах узла RefNode, на место их ставит матрица этого узла.
    // Skinned: вершины записаны в позе привязки. Поза покоя из описания от неё бывает отличной
    //   (Писец в позе привязки висит перед троном, в позе покоя — сидит в нём), поэтому вершина
    //   пересчитывается через кости: сумма по костям вес × (матрица кости × inverseBind).
    //   Вершины без весов (ткань, ClothVisual) остаются как записаны.
    // Если узла или кости нет в скелете, часть остаётся как в файле, а в problem() — что не нашлось.
    //
    // Когда поза скелета сменилась (кадр анимации), вызывается refresh() — и apply() даёт новые места.
    // Хранит указатели на матрицы ModelSkeleton: тот должен жить дольше.
    class PartPlacement
    {
    public:
        // без узла: вершины остаются как записаны (так стоит земля — она уже в координатах мира)
        PartPlacement() = default;

        // description — номер ресурса-описания части в ModelAssets (в его скелете узлы ищутся первыми)
        PartPlacement(const mesh::Part &part, const ModelSkeleton &skeleton, std::size_t description,
                      std::string_view refNode)
        {
            if (part.kind == mesh::Part::Kind::Static)
            {
                if (refNode.empty())
                    return;
                if (const auto *world = skeleton.find(refNode, description))
                    bones_.push_back({world, kIdentity}); // статичная часть — как одна кость без привязки
                else
                    problem_ = "узел " + std::string(refNode) + " не найден, часть стоит не на месте";
                refresh();
                return;
            }

            bones_.reserve(part.bones.size());
            for (const auto &bone : part.bones)
            {
                const auto *world = skeleton.find(bone.name, description);
                if (!world)
                {
                    problem_ = "кость " + bone.name + " не найдена, часть показана в позе привязки";
                    bones_.clear();
                    return;
                }
                // inverseBind записана по строкам с переносом в последней строке — в памяти это
                // то же самое, что матрица по столбцам, поэтому берётся как есть
                bones_.push_back({world, bone.inverseBind});
            }
            skinned_ = true;
            refresh();
        }

        // пересчитать матрицы под текущую позу скелета
        void refresh()
        {
            matrices_.resize(bones_.size());
            for (std::size_t i = 0; i < bones_.size(); ++i)
                matrices_[i] = math3d::multiply(*bones_[i].world, bones_[i].inverseBind);
        }

        // Матрицы «вершина из файла → модель» в текущей позе. Skinned: по одной на кость части
        // (номера — Vertex::joints). Static: одна, матрица узла. Пусто — часть остаётся как в файле.
        [[nodiscard]] std::span<const math3d::Mat4> matrices() const noexcept { return matrices_; }

        // позиция, нормаль и касательная вершины в пространстве модели (нормаль и касательная не нормированы)
        void apply(const mesh::Vertex &v, math3d::Vec3 &position, math3d::Vec3 &normal,
                   math3d::Vec3 &tangent) const noexcept
        {
            position = {v.position[0], v.position[1], v.position[2]};
            normal = {v.normal[0], v.normal[1], v.normal[2]};
            tangent = {v.tangent[0], v.tangent[1], v.tangent[2]};
            if (matrices_.empty())
                return;
            if (!skinned_)
            {
                position = math3d::transformPoint(matrices_.front(), position);
                normal = math3d::transformDirection(matrices_.front(), normal);
                tangent = math3d::transformDirection(matrices_.front(), tangent);
                return;
            }

            math3d::Vec3 p{}, n{}, t{};
            float total = 0;
            for (std::size_t i = 0; i < 4; ++i)
            {
                const float weight = v.weights[i];
                if (weight <= 0 || v.joints[i] >= matrices_.size())
                    continue;
                const auto &bone = matrices_[v.joints[i]];
                p = p + math3d::transformPoint(bone, position) * weight;
                n = n + math3d::transformDirection(bone, normal) * weight;
                t = t + math3d::transformDirection(bone, tangent) * weight;
                total += weight;
            }
            if (total < kNoWeights)
                return; // у вершины нет весов
            position = p * (1.0f / total);
            normal = n;
            tangent = t;
        }

        [[nodiscard]] const std::string &problem() const noexcept { return problem_; }

        // вершина с суммой весов меньше этой считается вершиной без весов
        static constexpr float kNoWeights = 0.5f;

    private:
        static constexpr math3d::Mat4 kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

        struct Bone
        {
            const math3d::Mat4 *world = nullptr; // текущая матрица узла в ModelSkeleton
            math3d::Mat4 inverseBind{};
        };

        std::vector<Bone> bones_;
        std::vector<math3d::Mat4> matrices_; // узел × inverseBind
        bool skinned_ = false;
        std::string problem_;
    };
} // namespace assets
