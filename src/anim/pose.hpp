#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

#include "binding.hpp"
#include "clip.hpp"
#include "math3d.hpp"
#include "skeleton.hpp"
#include "track.hpp"

namespace anim
{
    // значение между ключами: до первого ключа — первый, после последнего — последний
    template <class T, class Mix>
    [[nodiscard]] T sample(std::span<const Key<T>> keys, float frame, Mix mix)
    {
        const auto after = std::ranges::upper_bound(keys, frame, {}, [](const Key<T> &k) { return static_cast<float>(k.frame); });
        if (after == keys.begin())
            return keys.front().value;
        if (after == keys.end())
            return keys.back().value;
        const auto &a = *(after - 1), &b = *after;
        return mix(a.value, b.value, (frame - static_cast<float>(a.frame)) / static_cast<float>(b.frame - a.frame));
    }

    [[nodiscard]] inline Vector lerp(const Vector &a, const Vector &b, float t) noexcept
    {
        return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    }

    // поворот между двумя кватернионами по кратчайшей дуге
    [[nodiscard]] inline Quaternion slerp(const Quaternion &a, Quaternion b, float t) noexcept
    {
        float cosine = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
        if (cosine < 0)
        {
            cosine = -cosine;
            for (auto &v : b)
                v = -v;
        }
        float wa = 1 - t, wb = t;
        if (cosine < 0.9999f)
        {
            const float angle = std::acos(cosine), sine = std::sin(angle);
            wa = std::sin((1 - t) * angle) / sine;
            wb = std::sin(t * angle) / sine;
        }
        Quaternion q{a[0] * wa + b[0] * wb, a[1] * wa + b[1] * wb, a[2] * wa + b[2] * wb, a[3] * wa + b[3] * wb};
        const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (auto &v : q)
            v /= length;
        return q;
    }

    // Матрица узла из смещения, кватерниона и масштаба.
    // У игры поворот по кватерниону идёт в обратную сторону от привычной (как у сопряжённого).
    // Видно по сундуку chest_rare: узел Bone_Lid_broke_01 в позе покоя повёрнут на (0, -13°, -4°),
    // а первый ключ его дорожки — кватернион (0, +0.11, +0.04, 0.99): знаки обратные.
    [[nodiscard]] inline math3d::Mat4 compose(const Vector &p, const Quaternion &q, const Vector &s) noexcept
    {
        const float x = q[0], y = q[1], z = q[2], w = q[3];
        return {(1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y - w * z) * s[0], 2 * (x * z + w * y) * s[0], 0,
                2 * (x * y + w * z) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z - w * x) * s[1], 0,
                2 * (x * z - w * y) * s[2], 2 * (y * z + w * x) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0,
                p[0], p[1], p[2], 1};
    }

    // Матрицы всех узлов скелета (узел → модель) в кадре frame клипа.
    //
    // Узел без дорожки стоит как в позе покоя относительно родителя. У узла с дорожкой смещение
    // и поворот берутся из неё, масштаб — из дорожки или единичный. Если на один узел приходится
    // несколько дорожек, они смешиваются по весам (Track::weight; отрицательный вес — доля поверх уже набранного).
    inline void pose(const skeleton::Skeleton &skeleton, const Clip &clip, const Binding &binding, float frame,
                     std::vector<math3d::Mat4> &worlds)
    {
        struct Local
        {
            Vector position{}, scale{1, 1, 1};
            Quaternion rotation{0, 0, 0, 1};
            float weight = 0;
            bool hasRotation = false, touched = false;
        };
        const auto count = skeleton.nodes.size();
        std::vector<Local> locals(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto &node = skeleton.nodes[i];
            locals[i].position = {node.position.x, node.position.y, node.position.z};
            locals[i].scale = {node.scale.x, node.scale.y, node.scale.z};
        }

        for (std::size_t t = 0; t < clip.tracks.size() && t < binding.nodes.size(); ++t)
        {
            if (!binding.nodes[t])
                continue;
            const auto &track = clip.tracks[t];
            auto &local = locals[*binding.nodes[t]];

            float alpha = 1; // доля этой дорожки в итоге
            if (local.weight == 0)
                local.weight = track.weight < 0 ? 1 : track.weight;
            else if (track.weight < 0)
            {
                local.weight = 1;
                alpha = -track.weight;
            }
            else
            {
                local.weight += track.weight;
                alpha = local.weight > 0 ? track.weight / local.weight : 1;
            }

            if (!track.translations.empty())
                local.position = lerp(local.position, sample<Vector>(track.translations, frame, lerp), alpha);
            const Vector scale = track.scales.empty() ? Vector{1, 1, 1} : sample<Vector>(track.scales, frame, lerp);
            local.scale = local.touched ? lerp(local.scale, scale, alpha) : scale;
            if (!track.rotations.empty())
            {
                const auto rotation = sample<Quaternion>(track.rotations, frame, slerp);
                local.rotation = local.hasRotation ? slerp(local.rotation, rotation, alpha) : rotation;
                local.hasRotation = true;
            }
            local.touched = true;
        }

        worlds.resize(count);
        for (std::size_t i = 0; i < count; ++i) // родитель всегда раньше детей
        {
            const auto &node = skeleton.nodes[i];
            const auto &local = locals[i];
            const auto matrix = local.hasRotation
                                    ? compose(local.position, local.rotation, local.scale)
                                    : math3d::compose({local.position[0], local.position[1], local.position[2]},
                                                      node.rotation,
                                                      {local.scale[0], local.scale[1], local.scale[2]});
            worlds[i] = node.parent ? math3d::multiply(worlds[*node.parent], matrix) : matrix;
        }
    }
} // namespace anim
