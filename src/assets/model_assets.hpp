#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "asset.hpp"
#include "asset_kind.hpp"
#include "catalog_entry.hpp"

namespace assets
{
    // Результат запроса: ресурсы одной модели в порядке связей
    // (части → меши → материалы → текстуры, затем анимации).
    struct ModelAssets
    {
        const catalog::Entry *model = nullptr;
        std::vector<Asset> assets;
        std::vector<std::string> missing; // связи, которые никуда не привели: "текстура foo_diff (материал Bar)"

        [[nodiscard]] std::size_t count(AssetKind k) const noexcept
        {
            std::size_t n = 0;
            for (const auto &a : assets)
                n += a.kind == k;
            return n;
        }

        [[nodiscard]] std::vector<const Asset *> of(AssetKind k) const
        {
            std::vector<const Asset *> out;
            for (const auto &a : assets)
                if (a.kind == k)
                    out.push_back(&a);
            return out;
        }
    };
} // namespace assets
