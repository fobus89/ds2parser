#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "math3d.hpp"
#include "model_skeleton.hpp"
#include "part.hpp"
#include "vertex.hpp"

namespace assets
{
    // Куда поставить часть меша в модели — в позе покоя скелета.
    //
    // Static: вершины записаны в координатах узла RefNode, на место их ставит матрица этого узла.
    // Skinned: вершины записаны в позе привязки. Поза покоя из описания от неё бывает отличной
    //   (Писец в позе привязки висит перед троном, в позе покоя — сидит в нём), поэтому вершина
    //   пересчитывается через кости: сумма по костям вес × (матрица кости в покое × inverseBind).
    //   Вершины без весов (ткань, ClothVisual) остаются как записаны.
    // Если узла или кости нет в скелете, часть остаётся как в файле, а в problem() — что не нашлось.
    class PartPlacement
    {
    public:
        // description — номер ресурса-описания части в ModelAssets (в его скелете узлы ищутся первыми)
        PartPlacement(const mesh::Part &part, const ModelSkeleton &skeleton, std::size_t description,
                      std::string_view refNode)
        {
            if (part.kind == mesh::Part::Kind::Static)
            {
                if (refNode.empty())
                    return;
                if (const auto *node = skeleton.find(refNode, description))
                    node_ = node->world;
                else
                    problem_ = "узел " + std::string(refNode) + " не найден, часть стоит не на месте";
                return;
            }

            palette_.reserve(part.bones.size());
            for (const auto &bone : part.bones)
            {
                const auto *node = skeleton.find(bone.name, description);
                if (!node)
                {
                    problem_ = "кость " + bone.name + " не найдена, часть показана в позе привязки";
                    palette_.clear();
                    return;
                }
                // inverseBind записана по строкам с переносом в последней строке — в памяти это
                // то же самое, что матрица по столбцам, поэтому берётся как есть
                palette_.push_back(math3d::multiply(node->world, bone.inverseBind));
            }
        }

        // позиция, нормаль и касательная вершины в пространстве модели (нормаль и касательная не нормированы)
        void apply(const mesh::Vertex &v, math3d::Vec3 &position, math3d::Vec3 &normal,
                   math3d::Vec3 &tangent) const noexcept
        {
            position = {v.position[0], v.position[1], v.position[2]};
            normal = {v.normal[0], v.normal[1], v.normal[2]};
            tangent = {v.tangent[0], v.tangent[1], v.tangent[2]};
            if (node_)
            {
                position = math3d::transformPoint(*node_, position);
                normal = math3d::transformDirection(*node_, normal);
                tangent = math3d::transformDirection(*node_, tangent);
                return;
            }
            if (palette_.empty())
                return;

            math3d::Vec3 p{}, n{}, t{};
            float total = 0;
            for (std::size_t i = 0; i < 4; ++i)
            {
                const float weight = v.weights[i];
                if (weight <= 0 || v.joints[i] >= palette_.size())
                    continue;
                const auto &bone = palette_[v.joints[i]];
                p = p + math3d::transformPoint(bone, position) * weight;
                n = n + math3d::transformDirection(bone, normal) * weight;
                t = t + math3d::transformDirection(bone, tangent) * weight;
                total += weight;
            }
            if (total < 0.5f)
                return; // у вершины нет весов
            position = p * (1.0f / total);
            normal = n;
            tangent = t;
        }

        [[nodiscard]] const std::string &problem() const noexcept { return problem_; }

    private:
        std::optional<math3d::Mat4> node_;  // Static
        std::vector<math3d::Mat4> palette_; // Skinned: по матрице на кость части
        std::string problem_;
    };
} // namespace assets
