#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "bod_document.hpp"
#include "math3d.hpp"
#include "placement.hpp"
#include "worlds.hpp"

namespace world
{
    // Что расставлено в комнате: объекты слоёв мира, у которых RegionID — регион этой комнаты.
    //
    //   world::RoomObjects objects{worlds};
    //   for (const auto &placement : objects.of("world_z1_twn_r02"))   // 107 объектов: лестницы, статуи, эффекты
    //
    // Слои мира читаются при первом запросе комнаты из этого мира и остаются в памяти
    // (у первой зоны это 1335 документов и 32 674 объекта). Worlds должен жить дольше.
    class RoomObjects
    {
    public:
        explicit RoomObjects(const Worlds &worlds) : worlds_{worlds}
        {
            for (std::size_t w = 0; w < worlds.entries().size(); ++w)
                for (const auto &region : worlds.regions(worlds.entries()[w]))
                    homes_.emplace(region.room, Home{w, region.id});
        }

        // пусто — комнаты нет в worlds.bin или в ней ничего не расставлено
        [[nodiscard]] std::span<const Placement> of(std::string_view room)
        {
            const auto home = homes_.find(std::string(room));
            if (home == homes_.end())
                return {};
            auto world = loaded_.find(home->second.world);
            if (world == loaded_.end())
                world = loaded_.emplace(home->second.world, read(worlds_.entries()[home->second.world])).first;
            const auto found = world->second.byRegion.find(home->second.regionId);
            return found == world->second.byRegion.end() ? std::span<const Placement>{}
                                                         : std::span<const Placement>{found->second};
        }

    private:
        struct Home
        {
            std::size_t world = 0;      // номер в Worlds::entries()
            std::uint32_t regionId = 0;
        };
        using ByRegion = std::unordered_map<std::uint32_t, std::vector<Placement>>;

        // один прочитанный мир; на паспорта слоёв смотрят Placement::layer, поэтому список после чтения не меняется
        struct LoadedWorld
        {
            std::vector<Layer> layers;
            ByRegion byRegion;
        };

        static constexpr std::size_t kMaxDepth = 64;

        static math3d::Vec3 vector(const obsp::bod::Object &object, std::string_view property, math3d::Vec3 fallback)
        {
            const auto *value = object.find(property);
            if (!value || value->items.size() != 3)
                return fallback;
            const auto number = [](const obsp::bod::Value &item) {
                return item.tag == obsp::bod::Tag::F32 ? item.number : static_cast<float>(item.integer);
            };
            return {number(value->items[0]), number(value->items[1]), number(value->items[2])};
        }

        [[nodiscard]] LoadedWorld read(const WorldEntry &entry) const
        {
            LoadedWorld out;
            out.layers = worlds_.layers(entry);
            for (std::size_t i = 0; i < entry.layers.size(); ++i)
            {
                const auto doc = worlds_.document(entry.layers[i]);
                const auto *root = doc.rootObject();
                const auto *group = root ? root->find("Root") : nullptr;
                if (const auto *object = group ? doc.resolve(*group) : nullptr)
                    walk(doc, *object, out.layers[i], 0, out.byRegion);
            }
            return out; // список слоёв переезжает целиком: адреса паспортов не меняются
        }

        // Группа (WorldGroup) — только папка редактора: Position у объекта внутри неё уже мировая,
        // а не относительно группы. Проверено на первой зоне: 57 групп, 235 объектов в них,
        // все 235 стоят рядом с точкой группы, ни один — рядом с нулём.
        void walk(const obsp::bod::Document &doc, const obsp::bod::Object &group, const Layer &layer, std::size_t depth,
                  ByRegion &out) const
        {
            const auto *objects = group.find("Objects");
            if (!objects || depth > kMaxDepth)
                return;
            for (const auto &item : objects->items)
            {
                const auto *object = doc.resolve(item);
                if (!object)
                    continue;
                if (object->className.name == "WorldGroup")
                {
                    walk(doc, *object, layer, depth + 1, out);
                    continue;
                }
                Placement placement;
                placement.className = object->className.name;
                placement.layer = &layer;
                placement.matrix = math3d::compose(vector(*object, "Position", {}), vector(*object, "Rotation", {}),
                                                   vector(*object, "Scale", {1, 1, 1}));
                if (const auto *v = object->find("Name"); v && v->isText())
                    placement.name = v->text;
                if (const auto *v = object->find("ObjectName"); v && v->isText())
                    placement.objectName = v->text;
                if (const auto *v = object->find("PackageID"))
                    placement.packageId = static_cast<std::uint16_t>(v->integer);
                if (const auto *v = object->find("RegionID"))
                    placement.regionId = v->integer;
                out[placement.regionId].push_back(std::move(placement));
            }
        }

        const Worlds &worlds_;
        std::unordered_map<std::string, Home> homes_; // пакет комнаты → мир и регион
        std::unordered_map<std::size_t, LoadedWorld> loaded_; // прочитанные миры по номеру в Worlds::entries()
    };
} // namespace world
