#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "clip.hpp"
#include "name_hash.hpp"
#include "skeleton.hpp"

namespace anim
{
    // Какая дорожка клипа движет каким узлом скелета.
    // Дорожка называет кость строкой или хешем имени (nameHash, регистр как в скелете).
    // Дорожки для костей, которых в этом скелете нет, остаются без узла.
    struct Binding
    {
        std::vector<std::optional<std::size_t>> nodes; // по дорожкам клипа: номер узла
        std::size_t bound = 0;

        Binding() = default;

        Binding(const Clip &clip, const skeleton::Skeleton &skeleton)
        {
            std::unordered_map<std::string, std::size_t> byName;
            std::unordered_map<std::uint64_t, std::size_t> byHash;
            for (std::size_t i = 0; i < skeleton.nodes.size(); ++i)
            {
                byName.emplace(skeleton.nodes[i].name, i); // при одинаковых именах — первый узел
                byHash.emplace(nameHash(skeleton.nodes[i].name), i);
            }
            nodes.reserve(clip.tracks.size());
            for (const auto &track : clip.tracks)
            {
                std::optional<std::size_t> node;
                if (track.boneHash)
                {
                    if (const auto it = byHash.find(*track.boneHash); it != byHash.end())
                        node = it->second;
                }
                else if (const auto it = byName.find(track.boneName); it != byName.end())
                    node = it->second;
                nodes.push_back(node);
                bound += node.has_value();
            }
        }
    };
} // namespace anim
