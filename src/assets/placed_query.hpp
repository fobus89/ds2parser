#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "asset_query.hpp"
#include "catalog.hpp"
#include "catalog_entry.hpp"
#include "model_assets.hpp"
#include "placement.hpp"

namespace assets
{
    // Ресурсы предмета, расставленного в мире (world::Placement): что это за модель и где её меши.
    //
    //   assets::PlacedQuery placed{cat, query};
    //   if (const auto key = placed.key(placement); !key.empty())      // пусто — показывать нечего
    //       const auto model = placed.select(placement, Select::Meshes | Select::Materials | Select::Textures);
    //
    // Два вида предметов:
    //   StaticObject     → описание ObjectName в пакете PackageID (лестница, статуя, рельс);
    //   класс игры       → модель каталога с таким именем (double_door, z1_prop_crate_a_br).
    //                      Тёзок в разных пакетах различает список пакетов слоя (Layer::packageIds).
    // У света, триггеров, звуков и точек появления врагов модели нет — для них ключ пуст.
    class PlacedQuery
    {
    public:
        PlacedQuery(const catalog::Catalog &cat, AssetQuery &query) : query_{query}
        {
            for (const auto &entry : cat.entries())
                if (entry.kind == catalog::Entry::Kind::Model && entry.classRecord)
                    classes_[lower(entry.name)].push_back(&entry);
        }

        // У одинаковых предметов ключ один: по нему их ресурсы читают один раз и ставят много раз.
        [[nodiscard]] std::string key(const world::Placement &placement) const
        {
            if (placement.className == kStaticObject)
                return placement.objectName.empty() ? std::string{}
                                                    : std::to_string(placement.packageId) + "/" + placement.objectName;
            const auto *entry = classOf(placement);
            return entry ? entry->classRecord->fullName : std::string{};
        }

        [[nodiscard]] ModelAssets select(const world::Placement &placement, Select what)
        {
            if (placement.className == kStaticObject)
                return query_.selectObject(placement.packageId, placement.objectName, what);
            const auto *entry = classOf(placement);
            return entry ? query_.select(*entry, what) : ModelAssets{};
        }

        // модель каталога для объекта-класса; nullptr — у класса нет внешнего вида
        [[nodiscard]] const catalog::Entry *classOf(const world::Placement &placement) const
        {
            const auto found = classes_.find(lower(placement.className));
            if (found == classes_.end())
                return nullptr;
            const auto &namesakes = found->second;
            if (namesakes.size() > 1 && placement.layer)
                for (const auto *entry : namesakes)
                    if (entry->package && std::ranges::contains(placement.layer->packageIds, entry->package->packageId))
                        return entry;
            return namesakes.front();
        }

    private:
        static constexpr std::string_view kStaticObject = "StaticObject";

        static std::string lower(std::string_view text)
        {
            std::string out(text);
            for (auto &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        AssetQuery &query_;
        std::unordered_map<std::string, std::vector<const catalog::Entry *>> classes_; // имя класса маленькими буквами → модели
    };
} // namespace assets
