#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "asset_kind.hpp"
#include "json_text.hpp"
#include "json_value.hpp"
#include "tool.hpp"
#include "tool_context.hpp"

namespace mcp
{
    // Инструменты поиска: что есть в игре и из чего состоит модель или комната.
    class CatalogTools
    {
    public:
        explicit CatalogTools(ToolContext &context) : context_{context} {}

        [[nodiscard]] std::vector<Tool> tools()
        {
            return {
                {"search",
                 "Поиск по каталогу игры Darksiders II: модели (персонажи, предметы), комнаты уровней и локации. "
                 "Возвращает имена, по которым работают остальные инструменты.",
                 R"({"type":"object","properties":{"text":{"type":"string","description":"часть имени, регистр не важен; пусто — всё"},"kind":{"type":"string","enum":["model","room","area"],"description":"только модели, только комнаты или только локации; локация — все комнаты одного места, например Z1_Twn"},"limit":{"type":"integer","description":"сколько строк вернуть, по умолчанию 50"}}})",
                 [this](const JsonValue &a) { return search(a); }},
                {"resources",
                 "Ресурсы одной модели или комнаты — только тех видов, что попросили: например у Death только "
                 "анимации или только текстуры. Каждый ресурс в ответе один раз, со списком мест, где он используется. "
                 "Поле id передаётся в инструменты texture, material и animation.",
                 R"({"type":"object","required":["name"],"properties":{"name":{"type":"string","description":"имя модели или комнаты из search"},"kinds":{"type":"array","items":{"type":"string","enum":["description","mesh","material","texture","animation"]},"description":"какие виды ресурсов вернуть; не указано — все, кроме анимаций"},"contains":{"type":"string","description":"оставить ресурсы, в имени которых есть этот текст"},"limit":{"type":"integer","description":"сколько строк вернуть, по умолчанию 200"}}})",
                 [this](const JsonValue &a) { return resources(a); }},
                {"neighbours",
                 "Соседние комнаты: какие комнаты игра держит загруженными вместе с этой (по worlds.bin).",
                 R"({"type":"object","required":["room"],"properties":{"room":{"type":"string","description":"имя комнаты из search"}}})",
                 [this](const JsonValue &a) { return neighbours(a); }},
            };
        }

    private:
        static std::string_view kindName(catalog::Entry::Kind kind) noexcept
        {
            return kind == catalog::Entry::Kind::Room ? "room" : kind == catalog::Entry::Kind::Area ? "area" : "model";
        }

        static std::string_view kindName(assets::AssetKind kind) noexcept
        {
            switch (kind)
            {
            case assets::AssetKind::Description: return "description";
            case assets::AssetKind::Mesh: return "mesh";
            case assets::AssetKind::Material: return "material";
            case assets::AssetKind::Texture: return "texture";
            case assets::AssetKind::Animation: return "animation";
            }
            return "?";
        }

        static std::string lower(std::string_view text)
        {
            std::string out(text);
            for (auto &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        ToolResult search(const JsonValue &arguments) const
        {
            const auto needle = lower(arguments.string("text"));
            const auto kind = arguments.string("kind");
            const auto limit = static_cast<std::size_t>(arguments.integer("limit", 50));
            std::vector<std::string> rows;
            std::size_t total = 0;
            for (const auto *found : context_.cat.search(needle)) // точные совпадения идут первыми
            {
                const auto &entry = *found;
                if (!kind.empty() && kind != kindName(entry.kind))
                    continue;
                if (++total <= limit)
                    rows.push_back(JsonObject{}
                                       .add("name", entry.name)
                                       .add("kind", kindName(entry.kind))
                                       .add("class", entry.descriptionClass)
                                       .add("package", entry.package ? entry.package->name : std::string{})
                                       .add("rooms", entry.kind == catalog::Entry::Kind::Area ? entry.attachments.size() : 0)
                                       .text());
            }
            return {JsonObject{}.add("found", total).raw("shown", jsonArray(rows)).text(), {}, false};
        }

        ToolResult resources(const JsonValue &arguments) const
        {
            using assets::Select;
            const auto &entry = context_.entry(arguments.string("name"));
            auto wanted = Select::None;
            for (const auto &kind : arguments["kinds"].items)
                wanted = wanted | (kind.text == "description" ? Select::Descriptions
                                   : kind.text == "mesh"      ? Select::Meshes
                                   : kind.text == "material"  ? Select::Materials
                                   : kind.text == "texture"   ? Select::Textures
                                   : kind.text == "animation" ? Select::Animations
                                                              : Select::None);
            if (wanted == Select::None)
                wanted = Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures;
            // Чтобы сказать, где ресурс используется, нужны и те, кто на него ссылается: для текстур —
            // материалы, для материалов — меши. Они читаются в любом случае, в ответ идут только запрошенные виды.
            auto what = wanted;
            if (has(wanted, Select::Meshes | Select::Materials | Select::Textures))
                what = what | Select::Descriptions | Select::Meshes | Select::Materials;

            const auto model = context_.query.select(entry, what);
            const auto contains = lower(arguments.string("contains"));
            const auto limit = static_cast<std::size_t>(arguments.integer("limit", 200));
            std::vector<std::string> rows;
            std::size_t total = 0;
            for (std::size_t i = 0; i < model.assets.size(); ++i)
            {
                const auto &asset = model.assets[i];
                if (!has(wanted, assets::selectFor(asset.kind)) ||
                    (!contains.empty() && lower(asset.name).find(contains) == std::string::npos))
                    continue;
                if (++total > limit)
                    continue;
                // где используется: ресурсы, от которых к этому есть связь; у верхних — откуда пришёл (via)
                std::vector<std::string> users;
                for (const auto &link : model.links)
                    if (link.to == i)
                        users.push_back(quote(model.assets[link.from].name));
                if (users.empty())
                    users.push_back(quote(asset.via));
                rows.push_back(JsonObject{}
                                   .add("id", ToolContext::id(asset.resource))
                                   .add("kind", kindName(asset.kind))
                                   .add("name", asset.name)
                                   .add("bytes", std::size_t{asset.resource.entry->size})
                                   .raw("used_by", jsonArray(users))
                                   .text());
            }
            std::vector<std::string> missing;
            for (std::size_t i = 0; i < model.missing.size() && i < kMissingShown; ++i)
                missing.push_back(quote(model.missing[i]));
            return {JsonObject{}
                        .add("name", entry.name)
                        .add("found", total)
                        .raw("shown", jsonArray(rows))
                        .add("not_found", model.missing.size())
                        .raw("not_found_examples", jsonArray(missing))
                        .text(),
                    {}, false};
        }

        ToolResult neighbours(const JsonValue &arguments) const
        {
            const auto &entry = context_.entry(arguments.string("room"));
            if (!context_.links)
                throw std::runtime_error("worlds.bin не прочитан — соседи комнат недоступны");
            std::vector<std::string> rooms;
            for (const auto &name : context_.links->neighbours(entry.name))
                if (const auto *package = context_.cat.manifest().findPackage(name); package && package->inArchive())
                    rooms.push_back(quote(name));
            return {JsonObject{}.add("room", entry.name).raw("neighbours", jsonArray(rooms)).text(), {}, false};
        }

        static constexpr std::size_t kMissingShown = 20;

        ToolContext &context_;
    };
} // namespace mcp
