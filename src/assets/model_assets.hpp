#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "asset.hpp"
#include "asset_kind.hpp"
#include "catalog_entry.hpp"

namespace assets
{
    // Связь между двумя ресурсами результата — как строка таблицы связей в базе:
    // описание → меш, меш → материал, материал → текстура. Числа — номера в ModelAssets::assets.
    struct Link
    {
        std::size_t from = 0;
        std::size_t to = 0;
    };

    // Результат запроса: ресурсы одной модели в порядке связей
    // (части → меши → материалы → текстуры, затем анимации) и сами связи.
    // Каждый ресурс в списке один раз, даже если на него ведут несколько связей
    // (одна текстура у двух материалов). Связь есть, только если выбраны оба её конца.
    struct ModelAssets
    {
        const catalog::Entry *model = nullptr;
        std::vector<Asset> assets;
        std::vector<Link> links;
        std::vector<std::string> missing; // связи, которые никуда не привели: "текстура foo_diff (материал Bar)"

        [[nodiscard]] std::size_t count(AssetKind k) const noexcept
        {
            std::size_t n = 0;
            for (const auto &a : assets)
                n += a.kind == k;
            return n;
        }

        // номера ресурсов вида k, на которые есть связь от ресурса parent
        [[nodiscard]] std::vector<std::size_t> children(std::size_t parent, AssetKind k) const
        {
            std::vector<std::size_t> out;
            for (const auto &link : links)
                if (link.from == parent && assets[link.to].kind == k)
                    out.push_back(link.to);
            return out;
        }

        // ресурс вида k с именем name, на который есть связь от parent; nullopt — нет такого
        [[nodiscard]] std::optional<std::size_t> child(std::size_t parent, AssetKind k, std::string_view name) const
        {
            for (const auto &link : links)
                if (link.from == parent && assets[link.to].kind == k && assets[link.to].name == name)
                    return link.to;
            return std::nullopt;
        }

        // номера ресурсов вида k, от которых есть связь к ресурсу child
        [[nodiscard]] std::vector<std::size_t> parents(std::size_t child, AssetKind k) const
        {
            std::vector<std::size_t> out;
            for (const auto &link : links)
                if (link.to == child && assets[link.from].kind == k)
                    out.push_back(link.from);
            return out;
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
