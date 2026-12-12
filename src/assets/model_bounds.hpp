#pragma once

#include <algorithm>
#include <cstddef>

#include "asset_kind.hpp"
#include "math3d.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "model_assets.hpp"
#include "model_skeleton.hpp"
#include "part_placement.hpp"

namespace assets
{
    // Коробка в координатах мира: два угла. Пока в неё ничего не добавили, empty() == true.
    struct Bounds
    {
        math3d::Vec3 lo{}, hi{};
        bool any = false;

        [[nodiscard]] bool empty() const noexcept { return !any; }

        void add(math3d::Vec3 p) noexcept
        {
            if (!any)
                lo = hi = p;
            any = true;
            lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z)};
            hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z)};
        }

        void add(const Bounds &other) noexcept
        {
            if (other.any)
            {
                add(other.lo);
                add(other.hi);
            }
        }
    };

    // Коробка всех частей модели или комнаты на своих местах (в позе скелета skeleton).
    // Запрос должен включать описания и меши. По ней выбирается, какие куски земли нужны комнате.
    [[nodiscard]] inline Bounds modelBounds(const ModelAssets &model, const ModelSkeleton &skeleton)
    {
        Bounds out;
        for (std::size_t i = 0; i < model.assets.size(); ++i)
        {
            if (model.assets[i].kind != AssetKind::Mesh)
                continue;
            const mesh::Mesh parsed{model.assets[i].resource.data()};
            for (const auto &visual : meshVisuals(model, i))
            {
                if (visual.meshId >= parsed.parts.size())
                    continue;
                const auto &part = parsed.parts[visual.meshId];
                const PartPlacement placement{part, skeleton, visual.description, visual.refNode};
                for (std::size_t v = 0; v < part.vertexCount; ++v)
                {
                    math3d::Vec3 position{}, normal{}, tangent{};
                    placement.apply(part.vertex(v), position, normal, tangent);
                    out.add(position);
                }
            }
        }
        return out;
    }
} // namespace assets
